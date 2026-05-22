OPTS=-fno-pie -no-pie -fno-builtin -Wall -Wextra -Wno-unused-parameter -Wno-unused-variable -Wno-unused-but-set-variable -Werror -std=c17 -Wpedantic -O0 -g


all: http

http: http.o
	gcc $^ -o $@ $(OPTS)

http.o: http.c
	gcc $< -c -o $@ $(OPTS)

clean:
	rm -f *.o http
