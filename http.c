#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/epoll.h>
#include <assert.h>
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>

// Limits for buffers and simultaneous events
#define RMAX 4096 // Max size of incoming request
#define HMAX 1024 // Max size of HTTP headers
#define BMAX 1024 // Max size of HTTP body
#define EMAX 10   // Max number of epoll events/descriptors tracked

// Global buffers for handling requests and responses
static char request[RMAX+1];

static int HSIZE = 0;
static char header[HMAX];

static int BSIZE = 0;
static char body[BMAX];

// Buffer for storing data sent via POST /data
static char dataStored[BMAX];
static long int dataStoredSize = 6;

// Structure to map a client socket to an opened file descriptor (for static file serving)
struct descriptorPair{
    int clientfd;
    int fd;
};

// Array to hold active client-to-file mappings
static struct descriptorPair descriptors[EMAX];

// Initializes the descriptor mappings to empty (-1)
static void initialize_descriptors(){
    for(int i = 0; i < EMAX; i++){
        descriptors[i].clientfd = -1;
        descriptors[i].fd = -1;
    }
}

// Maps a client socket to a file descriptor when a file is requested
static void add_descriptor(int clientfd, int fd){
    for (int i = 0; i < EMAX; i++) {
        if (descriptors[i].clientfd == -1) {
            descriptors[i].clientfd = clientfd;
            descriptors[i].fd = fd;
            return;
        }
    }
    fprintf(stderr, "Descriptor array is full, cannot add new descriptor.\n");
}

// Cleans up the file descriptor associated with a client once the transfer is done
static void remove_descriptor(int clientfd){
    for(int i = 0; i < EMAX; i++){
        if(descriptors[i].clientfd == clientfd){
            close(descriptors[i].fd); // Close the file
            descriptors[i].clientfd = -1;
            descriptors[i].fd = -1;
            return;
        }
    }
}

// Looks up the file descriptor associated with a specific client socket
static int search_descriptor(int clientfd){
    for(int i = 0; i < EMAX; i++){
        if(descriptors[i].clientfd == clientfd){
            return descriptors[i].fd;
        }
    }
    return -1;
}

// Helper function to reliably send all bytes in a buffer
static void send_data(int clientfd, char buf[], int size){
    ssize_t amt, total = 0;
    do {
        amt = send(clientfd, buf + total, size - total, 0);
        total += amt;
    } while (total < size);
}

// Sends the constructed HTTP header and body to the client
static void send_response(int clientfd) {
    send_data(clientfd, header, HSIZE);
    send_data(clientfd, body, BSIZE);
}

// Creates, binds, and configures the listening server socket
static int open_listenfd(int port) {
    int listenfd = socket(AF_INET, SOCK_STREAM, 0);

    // Allow immediate reuse of the port after server restart
    int optval = 1;
    setsockopt(listenfd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));

    // Configure server address (localhost)
    static struct sockaddr_in server;
    server.sin_family = AF_INET;
    server.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &(server.sin_addr));

    bind(listenfd, (struct sockaddr*)&server, sizeof(server));
    listen(listenfd, 10); // Queue up to 10 connection requests

    return listenfd;
}

// Accepts a new incoming client connection
static int accept_connection(int listenfd){
    static struct sockaddr_in client;
    static socklen_t csize = sizeof(client);
    memset(&client, 0x00, sizeof(client));
    memset(&csize, 0x00, sizeof(csize));
    return accept(listenfd, (struct sockaddr*)&client, &csize);
}

// Helper to quickly format a simple 200 OK text response
void set_response(char * message){
    snprintf(header, HMAX, "HTTP/1.1 200 OK\r\nContent-Length: %ld\r\n\r\n", strlen(message));
    HSIZE = strlen(header);
    snprintf(body, BMAX,  "%s", message);
    BSIZE = strlen(body);
}

// Parses and routes incoming HTTP requests
int handle_request(int clientfd) {
    // Clear global buffers for the new request
    memset(request, 0x00, sizeof(request));
    memset(header, 0x00, sizeof(header));
    memset(body, 0x00, sizeof(body));
    HSIZE = 0;
    BSIZE = 0;

    // Read the incoming request
    ssize_t amt_a = recv(clientfd, request, RMAX, 0);
    request[amt_a] = '\0';

    // Route: GET requests
    if(strncmp("GET /", request, 5) == 0){
        char * url = strtok(request, " "); // "GET"
        url = strtok(NULL, " ");           // "/path"
        url = &url[1];                     // Strip leading '/'

        // GET /hello
        if(strcmp(url, "hello") == 0){
            set_response("greetings");
            
        // GET /headers (echoes back parsed headers)
        }else if(strcmp(url, "headers") == 0){
            // Ensure the request is properly terminated
            if(strncmp("\r\n\r\n", &request[amt_a-4], 4) != 0){
                snprintf(header, HMAX, "HTTP/1.1 400 Bad Request\r\n\r\n");
                HSIZE = strlen(header);
                BSIZE = 0;
                send_response(clientfd);
                return 0;
            }
            
            // Extract headers line by line
            char * headers = strtok(NULL, "\r");
            headers = strtok(NULL, "\r");

            while(headers != NULL){
                headers = &headers[1]; // Skip newline char
                
                // Prevent buffer overflow
                if(strlen(body) + strlen(headers) > BMAX){
                    snprintf(header, HMAX, "HTTP/1.1 413 Request Entity Too Large\r\n\r\n");
                    HSIZE = strlen(header);
                    BSIZE = 0;
                    send_response(clientfd);
                    return 0;
                }
                
                // Append header to response body
                if(strlen(headers) > 0){
                    char temp[BMAX];
                    char * eol = (strlen(body) != 0) ? "\r\n" : "";
                    snprintf(temp, BMAX+1, "%s%s%s", body, eol, headers);
                    snprintf(body, BMAX+1, "%s", temp);
                }
                headers = strtok(NULL, "\r");
            }
            snprintf(header, HMAX, "HTTP/1.1 200 OK\r\nContent-Length: %ld\r\n\r\n", strlen(body));
            HSIZE = strlen(header);
            BSIZE = strlen(body);
            
        // GET /stored (returns data previously sent via POST)
        }else if(strcmp(url, "stored") == 0){
            snprintf(header, HMAX, "HTTP/1.1 200 OK\r\nContent-Length: %ld\r\n\r\n", dataStoredSize);
            HSIZE = strlen(header);
            memcpy(body, dataStored, dataStoredSize);
            BSIZE = dataStoredSize;
            
        // GET /<file> (serves a static file)
        }else{
            int fd = open(url, O_RDONLY, 0644);
            struct stat buf;
            int check = fstat(fd, &buf);
            
            // Check if file exists and is a regular file
            if(check == -1 || S_ISREG(buf.st_mode) == 0){
                snprintf(header, HMAX, "HTTP/1.1 404 Not Found\r\n\r\n");
                HSIZE = strlen(header);
                BSIZE = 0;
                send_response(clientfd);
                return 0;
            }
            
            // Register file descriptor for async reading in the epoll loop
            add_descriptor(clientfd, fd);
            snprintf(header, HMAX, "HTTP/1.1 200 OK\r\nContent-Length: %ld\r\n\r\n", buf.st_size);
            HSIZE = strlen(header);
            send_data(clientfd, header, HSIZE);
            return 1; // Return 1 to tell main loop to switch to EPOLLOUT
        }
        
    // Route: POST requests
    } else if (strncmp("POST /", request, 6) == 0){
        // POST /data (stores body content in memory)
        if(strncmp(request, "POST /data", 10) == 0){
            char * content_length = strstr(request, "Content-Length: ");
            content_length += strlen("Content-Length: ");
            char * end = strstr(content_length, "\r");
            *end = '\0';
            int length = atoi(content_length);
            *end = '\r';
            
            // Validate payload size
            if(length > BMAX){
                snprintf(header, HMAX, "HTTP/1.1 413 Request Entity Too Large\r\n\r\n");
                HSIZE = strlen(header);
                BSIZE = 0;
                send_response(clientfd);
                return 0;
            }
            
            // Extract body and save it
            char * data = strstr(request, "\r\n\r\n") + 4;
            snprintf(header, HMAX, "HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n", length);
            HSIZE = strlen(header);
            memcpy(body, data, length);
            BSIZE = length;
            
            memcpy(dataStored, data, length);
            dataStoredSize = length;
        }else{
            snprintf(header, HMAX, "HTTP/1.1 400 Bad Request\r\n\r\n");
            HSIZE = strlen(header);
            BSIZE = 0;
        }
    // Route: Unsupported methods
    }else{ 
        snprintf(header, HMAX, "HTTP/1.1 400 Bad Request\r\n\r\n");
        HSIZE = strlen(header);
        send_data(clientfd, header, HSIZE);
        return 0;
    }

    // Send final response for standard requests
    send_response(clientfd);
    return 0;
}

int main(int argc, char * argv[]) {
    // Ensure correct usage: ./http <port>
    assert(argc == 2);
    int port = atoi(argv[1]);

    int listenfd = open_listenfd(port);

    // Initialize stored data buffer
    snprintf(dataStored, BMAX, "%s", "(NULL)");

    // Create epoll instance
    int epfd = epoll_create1(0);

    // Register listening socket with epoll to monitor incoming connections
    static struct epoll_event Event, event_list[EMAX];
    memset(&Event, 0x00, sizeof(Event));
    Event.events = EPOLLIN;
    Event.data.fd = listenfd;

    if(epoll_ctl(epfd, EPOLL_CTL_ADD, listenfd, &Event) == -1){
        perror("epoll_ctl");
        exit(EXIT_FAILURE);
    }

    initialize_descriptors();

    // Main event loop
    while (1) {
        // Wait for events on registered file descriptors
        int nfds = epoll_wait(epfd, event_list, EMAX, -1);
        if (nfds == -1) {
            perror("epoll_wait");
            exit(EXIT_FAILURE);
        }
        
        // Process all triggered events
        for (int i = 0; i < nfds; i ++){
            int fd = event_list[i].data.fd;
            
            // Event: Data is available to read (EPOLLIN)
            if (event_list[i].events == EPOLLIN){
                // Case 1: New connection on the listening socket
                if (fd == listenfd) {
                    int clientfd = accept_connection(listenfd);
                    Event.events = EPOLLIN;
                    Event.data.fd = clientfd;
                    // Add new client to epoll monitoring
                    if(epoll_ctl(epfd, EPOLL_CTL_ADD, clientfd, &Event) == -1){
                        perror("epoll_ctl");
                        exit(EXIT_FAILURE);
                    }
                // Case 2: Data from an existing client socket
                } else {
                    // Process request. Returns 1 if a file transfer needs to start.
                    if(handle_request(fd) == 0){
                        // Standard request completed, close connection
                        if(epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL) == -1){
                            perror("epoll_ctl");
                            exit(EXIT_FAILURE);
                        }
                        close(fd);
                    }else{
                        // File transfer required: switch epoll state to EPOLLOUT
                        Event.events = EPOLLOUT;
                        Event.data.fd = fd;
                        if(epoll_ctl(epfd, EPOLL_CTL_MOD, fd, &Event) == -1){
                            perror("epoll_ctl");
                            exit(EXIT_FAILURE);
                        }
                    }
                }
            // Event: Socket is ready to write (EPOLLOUT) - Used for file serving
            }else{
                int filefd = search_descriptor(fd);
                char strbuf[1024];
                
                // Read a chunk of the file
                ssize_t bytes_read = read(filefd, strbuf, sizeof(strbuf));
                
                if (bytes_read == 0) { // EOF reached, transfer complete
                    if(epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL) == -1){
                        perror("epoll_ctl");
                        exit(EXIT_FAILURE);
                    }
                    close(fd);
                    remove_descriptor(fd);
                } else if (bytes_read > 0) {
                    // Send chunk to client
                    send_data(fd, strbuf, bytes_read);
                } else { // Handle file read error
                    perror("read");
                    if (epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL) == -1) {
                        perror("epoll_ctl");
                        exit(EXIT_FAILURE);
                    }
                    close(fd);
                    remove_descriptor(fd);
                }
            }
        } 
    }

    return 0;
}