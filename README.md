
# Epoll HTTP Server

A lightweight, single-threaded, event-driven HTTP server written in C. This project utilizes Linux's `epoll` system call for efficient, asynchronous I/O, allowing it to handle multiple connections simultaneously without the overhead of multi-threading.

## Features

- **Event-Driven Architecture**: Uses `epoll` to handle both new incoming connections (`EPOLLIN`) and asynchronous file serving (`EPOLLOUT`).
- **Static File Serving**: Serves local text/html files by chunking file reads asynchronously.
- **REST-like Endpoints**:
  - `GET /hello`: Returns a basic "greetings" text response.
  - `GET /headers`: Parses the request's HTTP headers and echoes them back in the response body.
  - `GET /stored`: Retrieves the data currently saved in the server's memory.
  - `POST /data`: Accepts a raw payload (up to the buffer size limit) and saves it in the server's memory.

## Requirements

- **OS:** Linux (Requires the `epoll` API, which is Linux-specific).
- **Compiler:** GCC (GNU Compiler Collection).
- **Build Tool:** Make.

---

## 1. Building the Project

The project uses the provided `Makefile`. To compile the server, open your terminal in the project directory and run:

```bash
make
```

This will generate an executable named `http`.

To clean up the compiled `.o` files and the executable, you can run:

```bash
make clean
```

---

## 2. Running the Server

Start the server by executing the compiled binary and providing a port number as the first argument.

```bash
./http <port_number>
```

**Example:**

```bash
./http 8080
```

*Note: The server binds to `127.0.0.1` (localhost). It will keep running in the terminal until you stop it using `Ctrl + C`.*

---

## 3. Testing the Server

Once the server is running, open a **second terminal window** to test the endpoints using `curl`.

### A. Test the `/hello` endpoint

Returns a simple text greeting.

```bash
curl http://127.0.0.1:8080/hello
```

**Expected Output:**

```text
greetings
```

### B. Test the `/headers` endpoint

Echoes the HTTP headers sent by your client.

```bash
curl -H "X-Custom-Header: TestData" http://127.0.0.1:8080/headers
```

**Expected Output:**
*(Will display the raw HTTP headers sent by curl, including your custom header)*

### C. Test POSTing data to `/data`

Sends a payload to the server to be stored in memory.

```bash
curl -X POST -d "This is a test message" http://127.0.0.1:8080/data
```

**Expected Output:**

```text
This is a test message
```

### D. Test retrieving data from `/stored`

Retrieves the data you just saved in the previous step.

```bash
curl http://127.0.0.1:8080/stored
```

**Expected Output:**

```text
This is a test message
```

### E. Test Static File Serving

The server can serve files located in the same directory as the executable. First, create a dummy file:

```bash
echo "Testing static file delivery!" > test.txt
```

Then, request that file from the server:

```bash
curl http://127.0.0.1:8080/test.txt
```

**Expected Output:**

```text
Testing static file delivery!
```

### F. Test 404 Not Found

Request a file that doesn't exist to verify the error handling.

```bash
curl -i http://127.0.0.1:8080/doesnotexist.txt
```

**Expected Output:**

```text
HTTP/1.1 404 Not Found
```