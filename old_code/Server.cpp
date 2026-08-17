#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>   
#include <arpa/inet.h>    
#include <unistd.h>  
#include <cstring>        

using namespace std;

int main() {
    int sockfd;
    sockfd = socket(AF_INET, SOCK_STREAM, 0);

    if (sockfd < 0) {
        cerr << "Error opening socket" << endl;
        return 1;
    }

    int port = 5000; // Example port number

    struct sockaddr_in serv_addr;
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_addr.s_addr = INADDR_ANY;
    serv_addr.sin_port = htons(port);
    if (bind(sockfd, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        cerr << "Error on binding" << endl;
        return 1;
    }

    cout << "Listening for incoming connections from Virtual Nodes..." << endl;
    listen(sockfd, 5);

    struct sockaddr_in cli_addr;
    socklen_t clilen = sizeof(cli_addr);
    int newsockfd = accept(sockfd, (struct sockaddr *)&cli_addr, &clilen);
    if (newsockfd < 0) {
        cerr << "Error on accept" << endl;
        return 1;
    }

    cout << "Connection established with a Virtual Node." << endl;

    char buffer[256];
    bzero(buffer, 256);
    int n = read(newsockfd, buffer, 255);
    if (n < 0) {
        cerr << "Error reading from socket" << endl;
        return 1;
    }
    cout << "Received message: " << buffer << endl;
}