#include <stdio.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <string.h>
#include <unistd.h>

#include <stdlib.h>

#define BACKLOG 10
#define BUFFER_CAPACITY 8192*2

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
    HEAD,
    INCORRECT
} typedef RequestType;

struct RequestInfo {
    RequestType requestType;
    char path[1024];
    int content_length;
} typedef RequestInfo;


void handle_conversation(int new_fd);
void handle_one_request(int new_fd, char buffer_one_request[]);
void clear_one_request(char buffer[], int request_new_start_index);
RequestInfo find_Request_Info(char buffer[]);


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

        //printf("%s",buffer);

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

    RequestInfo info = find_Request_Info(buffer_one_request);
    printf(":::%i\n",info.requestType);
    printf(":::%s\n", info.path);

    char response[1024];
    memset(response, 0, 1024);

    switch(info.requestType) {
        case INCORRECT:
            strcpy(response, "HTTP/1.1 400 Bad Request\r\n"
            "Content-Length: 0\r\n"
            "Connection: close\r\n"
            "\r\n");  
        break;
        case GET:
            if(strcmp(info.path,"/static/foo") == 0) {
                strcpy(response, "HTTP/1.1 200 OK\r\n"
                "Content-Length: 3\r\n"
                "\r\nFoo"); 
            } else if (strcmp(info.path,"/static/bar") == 0) {
                 strcpy(response, "HTTP/1.1 200 OK\r\n"
                "Content-Length: 3\r\n"
                "\r\nBar");                
            } else if (strcmp(info.path,"/static/baz") == 0) {
                strcpy(response, "HTTP/1.1 200 OK\r\n"
                "Content-Length: 3\r\n"
                "\r\nBaz");  
            } else {
                strcpy(response, "HTTP/1.1 404 Not Found\r\n"
                "Content-Length: 0\r\n"
                "Connection: close\r\n"
                "\r\n");   
            }
        break;
        default:
            strcpy(response, "HTTP/1.1 501 Not Implemented\r\n"
            "Content-Length: 0\r\n"
            "Connection: close\r\n"
            "\r\n");   
        break;
    }

    //char t[] = "Reply\r\n\r\n";

    send(new_fd, response, strlen(response),0); //do not take sizeof(), only send actual message length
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

//make more readable
RequestInfo find_Request_Info(char buffer[]) {

    RequestInfo info;

    info.content_length = -1;

    char method[16];
    char path[1024];
    char version[16];


    if(sscanf(buffer, "%15s %1023s %15s", method, path, version) != 3) { //returns number of arguments read
        info.requestType = INCORRECT;
    }

    int start_length = strlen(method) + strlen(path) + strlen(version); //does not include \r\n jeweils ()
    start_length = start_length + strlen("\r\n\r\n");

    if(strlen(method) == 0 || strlen(path) == 0 || strlen(version) == 0) {
        info.requestType = INCORRECT;
    }

    strcpy(info.path,path);

    if(strcmp(method, "GET") == 0) {
        info.requestType = GET;
    } else if(strcmp(method, "PUT") == 0) {
        info.requestType = PUT;
    } else if(strcmp(method, "DELETE") == 0) {
        info.requestType = DELETE;
    } else if(strcmp(method, "POST") == 0) {
        info.requestType = POST;
    } else if(strcmp(method, "HEAD") == 0) {
        info.requestType = HEAD;
    } else {
        info.requestType = INCORRECT;
        return info;
    }

    //look at headers <key>: <value>

    char* curent_pos = buffer + start_length;

    while(1) {
        char key[1024];
        memset(key,0,1023);
        char value[1024];
        memset(value,0,1023);

        int read = sscanf(curent_pos, "%1023s %1023s",key, value);
        if(read == 1 || read > 2) {
            info.requestType = INCORRECT;
            return info;
        } else if (read == 0) {
            break;
        } else if (read == EOF) {
            break;
        }

        curent_pos = curent_pos + (strlen(key) + strlen(value) + 3); //Leerzeichen + \r\n


        if(key[strlen(key) - 1] != ':') {
            info.requestType = INCORRECT;
            return info;
        }

        if(strcmp(key,"Content-Length:") == 0) {
            int i;
            sscanf(value, "%i", &i);
            info.content_length = i;
        }

    }
    
    return info;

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

