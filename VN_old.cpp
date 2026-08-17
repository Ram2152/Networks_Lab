// Operation of Virtual Node
// 1. Initialization
// a) Take IPAddress (and perhaps port) of ON in command-line argument
// b) Also take own UDP port as argument (can take own IP address also as argument or find
// it programmatically)
// c) Open and bind socket to own UDP port – exit on failure with appropriate error message
// 2. Interaction with Oracle Node
// a) Make TCP connection to ON at port 5000, soon after start
// b) Send CONNECT message to ON
// c) Listen (constantly/periodically) for LINK-STATE message
// d) On receiving LINK-STATE message, print to STDOUT in human-readable format, the
// neighbourhood link state. E.g. node E in given example network can print
// “E=0,C=1,D=7”

#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstring>
#include <memory>
#include <regex>
#include <vector>
#include <string>
#include <tuple>

using namespace std;

int connect_to_ON(const char* on_ip, const int on_port = 5000) {
    // Create socket and connect to Oracle Node
    int sockfd;
    sockfd = socket(AF_INET, SOCK_STREAM, 0);

    if (sockfd < 0) {
        cerr << "Error opening socket" << endl;
        return -1;
    }

    struct sockaddr_in serv_addr;
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_addr.s_addr = inet_addr(on_ip);
    serv_addr.sin_port = htons(on_port);

    if (connect(sockfd, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        cerr << "Error connecting to Oracle Node" << endl;
        close(sockfd);
        return -1;
    }
    cout << "Connected to Oracle Node at " << on_ip << ":" << on_port << endl;

    return sockfd;
}

uint32_t determine_local_ip() {
    // Create a UDP socket to determine local IP address
    int udp_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (udp_sock < 0) {
        cerr << "Error creating UDP socket" << endl;
        exit(1);
    }

    struct sockaddr_in remote_addr{};
    remote_addr.sin_family = AF_INET;
    remote_addr.sin_port = htons(53); // DNS port
    inet_pton(AF_INET, "8.8.8.8", &remote_addr.sin_addr);
    connect(udp_sock, (struct sockaddr*)&remote_addr, sizeof(remote_addr));
    struct sockaddr_in local_addr{};
    socklen_t addr_len = sizeof(local_addr);
    getsockname(udp_sock, (struct sockaddr*)&local_addr, &addr_len);
    close(udp_sock);
    return local_addr.sin_addr.s_addr;
}

class ConnectMsg {
    uint32_t vn_ip;
    uint32_t vn_udp_port;

public:
    ConnectMsg(uint32_t ip, uint32_t port) : vn_ip(ip), vn_udp_port(port) {}

    // Serialize the message to a string format
    unique_ptr<char[]> serialize() {
        size_t total_size = 8;
        unique_ptr<char[]> buffer(new char[total_size]);

        memcpy(buffer.get(), &vn_ip, 4);
        memcpy(buffer.get() + 4, &vn_udp_port, 4);
        
        return buffer;
    }
};

vector<tuple<char, int, int, int>> parse_link_state(char* msg, size_t msg_size) {
    // My buffer has the LINK-STATE message in binary format
    // It has 13*n bytes. Where, in each 13-byte segment, First byte is the alphabetical ID of the node, Next 4 bytes are IP address, Next 4 bytes are UDP port, Next 4 bytes are cost

    vector<tuple<char, int, int, int>> result;

    size_t pos = 0;
    while (pos < msg_size) {
        char node = msg[pos++];
        int32_t ip;
        memcpy(&ip, &msg[pos], 4);
        pos += 4;
        int32_t port;
        memcpy(&port, &msg[pos], 4);
        pos += 4;
        int32_t cost;
        memcpy(&cost, &msg[pos], 4);
        pos += 4;
        result.emplace_back(node, ip, port, cost);
    }

    return result;
}

void print_link_state(const vector<tuple<char, int, int, int>>& ls) {
    for (auto& [node, a, b, c] : ls) {
        if ( c == 0 ) continue; // Skip self-loop
        cout << ",";
    }
    cout << "\b " << endl; // To remove the last comma
}



int main(int argc, char *argv[]) {
    // Command line arguments for ON's IP address and own UDP port
    if (argc < 3) {
        cerr << "Usage: " << argv[0] << " <ON_IP_Address> <VN_UDP_Port>" << endl;
        return 1;
    }

    const char* on_ip = argv[1];
    const int own_udp_port = atoi(argv[2]);

    int TCP_sockfd = connect_to_ON(on_ip);

    // Determine local IP by creating a UDP socket and connecting to an external address
    uint32_t vn_ip = determine_local_ip();
    cout << "[DEBUG] Local IP: " << inet_ntoa(*(in_addr*)&vn_ip) << endl;

    ConnectMsg connect_msg(vn_ip, htonl(own_udp_port));
    unique_ptr<char[]> serialized_msg = connect_msg.serialize();

    // Send CONNECT message to Oracle Node
    int n = send(TCP_sockfd, serialized_msg.get(), 8, 0);
    if (n < 0) {
        cerr << "Error writing to socket" << endl;
        close(TCP_sockfd);
        return 1;
    }
    cout << "Sent CONNECT message to Oracle Node." << endl;

    vector<tuple<char, int, int, int>> link_state_info;

    while (true) {
        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(TCP_sockfd, &readfds);

        struct timeval tv{};
        tv.tv_sec = 5;   // Poll every 5 seconds
        tv.tv_usec = 0;

        int activity = select(TCP_sockfd + 1, &readfds, nullptr, nullptr, &tv);

        if (activity < 0) {
            cerr << "Select error." << endl;
            break;
        } else if (activity == 0) {
            // Timeout – no message received, do other work
            // cout << "[VN] No LINK-STATE message yet, doing other computation..." << endl;

            // You can place your other computation here
            // e.g. simulate routing update, send UDP message, etc.
            continue;
        }

        if (FD_ISSET(TCP_sockfd, &readfds)) {
            char buffer[1024];
            bzero(buffer, sizeof(buffer));

            int n = recv(TCP_sockfd, buffer, sizeof(buffer) - 1, 0);
            if (n <= 0) {
                cerr << "Oracle Node closed the connection." << endl;
                break;
            }

            link_state_info = parse_link_state(buffer, n);
            print_link_state(link_state_info);
        }
    }

    

    close(TCP_sockfd);
}