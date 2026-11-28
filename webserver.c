#include <stdio.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <string.h>
#include <unistd.h>

#include <stdlib.h>

#define BACKLOG 10
#define BUFFER_CAPACITY 8192

// https://en.wikipedia.org/wiki/C_data_types
// COMPILE + RUN: make -C build && ./build/webserver 

//printf 'GET /index.html HTTP/1.1\r\nHost: localhost:1234\r\nConnection: close\r\n\r\n GET /index.html HTTP/1.1\r\nHost: localhost:1234\r\nConnection: close\r\n\r\n' | nc 127.0.0.1 1234

//git push -u origin main

//./test/check_submission.sh praxis1


enum RequestType {
    GET,
    POST,
    PUT,
    DELETE,
    INCORRECT
} typedef RequestType;

struct RequestInfo {
    RequestType requestType;
    int content_length;
} typedef RequestInfo;


void handle_conversation(int new_fd);
void handle_one_request(int new_fd, char buffer_one_request[]);
void clear_one_request(char buffer[], int request_new_start_index);


int main(int argc, char* arguments_in[]) { // port_in[0] -> program name, port_in[1] -> IP, port[2] -> port

    if(argc != 3) {
        perror("INCORRECT_INPUT_ARGUMENT_AMOUNT");
        exit(1);
    }

    struct sockaddr_storage storage;
    socklen_t addr_size;
    struct addrinfo hints;
    struct addrinfo *res;

    int sockfd, new_fd; //file descriptors

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    if(getaddrinfo(arguments_in[1], arguments_in[2], &hints, &res) != 0) {
        perror("GETADDRINFO");
        exit(1);
    } 

    if((sockfd = socket(res->ai_family, res->ai_socktype, res->ai_protocol)) == -1) {
        perror("SOCKET");
        exit(1);
    }

    int yes = 1;
    if(setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) == -1) {
        perror("SETSOCKOPT");
        exit(1);
    }
    
    if(bind(sockfd, res->ai_addr, res->ai_addrlen) == -1) {
        perror("BIND");
        exit(1);
    }

    if(listen(sockfd, BACKLOG) == -1) {
        perror("LISTEN");
        exit(1);
    }

    addr_size = sizeof(storage);

    while(1) {
        if((new_fd = accept(sockfd, (struct sockaddr *)&storage, &addr_size)) == -1) {
            perror("ACCEPT");
            exit(1);
        }  
        
        handle_conversation(new_fd);

        close(new_fd);
    }
}

void handle_conversation(int new_fd) {


    char buffer[BUFFER_CAPACITY];
    memset(buffer,0,BUFFER_CAPACITY);
    char* buffer_write_ptr = buffer;
    int buffer_valid_bytes = 0;

    while(1) {
        int message_bytes_send = recv(new_fd, buffer_write_ptr, BUFFER_CAPACITY - buffer_valid_bytes - 1, 0);
        if(message_bytes_send < 0) {
            perror("RECV");
            exit(1);
        } else if(message_bytes_send == 0) { //transmission finished succesfully
            return;
        }

        buffer_valid_bytes = buffer_valid_bytes + message_bytes_send;
        buffer_write_ptr = buffer_write_ptr + message_bytes_send;

        printf("%s",buffer);

        //check if html is complete after recv, there could be multiple

        while(1) {
            char* request_end_ptr = strstr(buffer, "\r\n\r\n");
            if(request_end_ptr == NULL) { 
                break;
            }

            int request_new_start_index = request_end_ptr - buffer + 4;

            //create sanitized char[]
            char buffer_one_request[BUFFER_CAPACITY];
            memset(buffer_one_request,0,BUFFER_CAPACITY);
            for(int i = 0; i < request_new_start_index; i++) {
                buffer_one_request[i] = buffer[i];
            }

            handle_one_request(new_fd, buffer_one_request);

            clear_one_request(buffer, request_new_start_index);

            buffer_valid_bytes = buffer_valid_bytes - request_new_start_index;
            buffer_write_ptr = buffer_write_ptr - request_new_start_index;
        }
    }
}

void handle_one_request(int new_fd, char buffer_one_request[]) { //terminates with \0

    

    char reply[] = "HTTP/1.1 400 Bad Request\r\n"
            "Content-Length: 0\r\n"
            "Connection: close\r\n"
            "\r\n";
    send(new_fd, reply, sizeof(reply)-1,0);
}

void clear_one_request(char buffer[], int request_new_start_index) {
    int j = 0;
    for(int i = request_new_start_index; i < BUFFER_CAPACITY; i++) {
        buffer[j] = buffer[i];
        j++;
    }
    while(j < BUFFER_CAPACITY) {
        buffer[j] = '\0';
        j++;
    }
}


//accepts takes one connection from stack, starts exchange with it
//one socket can keep sending info (get via receive)

//receive = write in buffer at curent pointer
//after each receive -> check if http request complete
//if yes: 
    //handle that request (send sanitized one request string)
    //delete request from buffer + reset curent pointer

//if no: keep on receiving (update curent pointer)
// close socket if recv == 0 (succesfull finished signal)

// -- handle http request:
// parse info from buffer data
// write back based on info struct

// -- delete request from buffer
// needs pointer to start of buffer + pointer to end of message

// buffer for each transaction (no interchange between them)

