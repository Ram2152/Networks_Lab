#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstring>
#include <memory>
#include <vector>
#include <string>
#include <tuple>
#include <map>
#include <utility>
#include <iomanip>
#include <cerrno>

using namespace std;

// [Previous functions unchanged: connect_to_ON, determine_local_ip, ConnectMsg, LSP, parse_link_state, print_graph]

int connect_to_ON(const char* on_ip, const int on_port = 5000) {
    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        cerr << "Error opening socket" << endl;
        return -1;
    }

    struct sockaddr_in serv_addr{};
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
    int udp_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (udp_sock < 0) {
        cerr << "Error creating UDP socket" << endl;
        exit(1);
    }

    struct sockaddr_in remote_addr{};
    remote_addr.sin_family = AF_INET;
    remote_addr.sin_port = htons(53);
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

    unique_ptr<char[]> serialize() {
        unique_ptr<char[]> buffer(new char[8]);
        memcpy(buffer.get(), &vn_ip, 4);
        memcpy(buffer.get() + 4, &vn_udp_port, 4);
        return buffer;
    }
};

class LSP {
    char origin_id;
    uint32_t sequence;
    vector<pair<char, int32_t>> links;

public:
    LSP(char id, uint32_t seq, const vector<pair<char, int32_t>>& lnks)
        : origin_id(id), sequence(seq), links(lnks) {}

    unique_ptr<char[]> serialize(size_t& size) {
        size = 1 + 4 + 4 + links.size() * (1 + 4);
        unique_ptr<char[]> buffer(new char[size]);
        size_t pos = 0;
        buffer[pos++] = origin_id;
        uint32_t seq_net = htonl(sequence);
        memcpy(&buffer[pos], &seq_net, 4); pos += 4;
        uint32_t count_net = htonl(links.size());
        memcpy(&buffer[pos], &count_net, 4); pos += 4;
        for (const auto& [neigh, cost] : links) {
            buffer[pos++] = neigh;
            int32_t cost_net = htonl(cost);
            memcpy(&buffer[pos], &cost_net, 4); pos += 4;
        }
        return buffer;
    }
};

vector<tuple<char, uint32_t, uint32_t, int32_t>> parse_link_state(char* msg, size_t msg_size) {
    vector<tuple<char, uint32_t, uint32_t, int32_t>> result;
    size_t pos = 0;
    while (pos + 13 <= msg_size) {
        char node = msg[pos++];
        uint32_t ip;
        memcpy(&ip, &msg[pos], 4); pos += 4;
        uint32_t port;
        memcpy(&port, &msg[pos], 4); pos += 4;
        int32_t cost;
        memcpy(&cost, &msg[pos], 4); pos += 4;
        result.emplace_back(node, ip, port, cost);
    }
    return result;
}

void print_graph(const map<char, tuple<uint32_t, vector<pair<char, int32_t>>>>& lsdb) {
    cout << "CURRENT NETWORK GRAPH:" << endl;
    vector<string> edges;
    for (const auto& [node, data] : lsdb) {
        const auto& [seq, links] = data;
        for (const auto& [neigh, cost] : links) {
            if (cost != 0) {
                edges.push_back(string(1, node) + "=" + string(1, neigh) + ":" + to_string(cost));
            }
        }
    }
    if (edges.empty()) {
        cout << "(No edges)" << endl;
    } else {
        for (size_t i = 0; i < edges.size(); ++i) {
            cout << edges[i];
            if (i < edges.size() - 1) cout << ",";
            cout << endl;
        }
    }
    cout << "END OF GRAPH" << endl;
}

void send_udp_packet(int udp_sock, const char* dest_ip, int dest_port, const char* data, size_t data_size) {
    struct sockaddr_in dest_addr{};
    dest_addr.sin_family = AF_INET;
    dest_addr.sin_addr.s_addr = inet_addr(dest_ip);
    dest_addr.sin_port = htons(dest_port);

    int sent = sendto(udp_sock, data, data_size, 0,
                      (struct sockaddr*)&dest_addr, sizeof(dest_addr));
    if (sent < 0) {
        cerr << "[ERROR] Failed to send UDP packet to " << dest_ip << ":" << dest_port
             << ": " << strerror(errno) << endl;
    } else {
        cout << "[DEBUG] Sent UDP packet to " << dest_ip << ":" << dest_port
             << " (" << sent << " bytes)" << endl;
    }
}

int main(int argc, char *argv[]) {
    if (argc < 3) {
        cerr << "Usage: " << argv[0] << " <ON_IP_Address> <VN_UDP_Port>" << endl;
        return 1;
    }

    const char* on_ip = argv[1];
    const int own_udp_port = atoi(argv[2]);
    uint32_t vn_ip = determine_local_ip();
    cout << "[DEBUG] Local IP: " << inet_ntoa(*(in_addr*)&vn_ip) << endl;

    // Create and bind UDP socket
    int udp_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (udp_sock < 0) {
        cerr << "Error opening UDP socket: " << strerror(errno) << endl;
        return 1;
    }

    struct sockaddr_in my_addr{};
    my_addr.sin_family = AF_INET;
    my_addr.sin_port = htons(own_udp_port);
    my_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(udp_sock, (struct sockaddr*)&my_addr, sizeof(my_addr)) < 0) {
        cerr << "Error binding UDP socket to port " << own_udp_port << ": " << strerror(errno) << endl;
        close(udp_sock);
        return 1;
    }
    cout << "UDP socket bound to port " << own_udp_port << endl;

    // Test sending a UDP packet to a specific port (e.g., 127.0.0.1:5002)
    char test_packet[] = {'A', 0, 0, 0, 1, 0, 0, 0, 1, 'B', 0, 0, 0, 5};
    send_udp_packet(udp_sock, "127.0.0.1", 5002, test_packet, sizeof(test_packet));

    int TCP_sockfd = connect_to_ON(on_ip);
    if (TCP_sockfd < 0) {
        close(udp_sock);
        return 1;
    }

    // Send CONNECT message
    ConnectMsg connect_msg(vn_ip, htonl(own_udp_port));
    unique_ptr<char[]> serialized_msg = connect_msg.serialize();
    cout << "[DEBUG] Sending CONNECT message: IP=" << inet_ntoa(*(in_addr*)&vn_ip)
         << ", Port=" << own_udp_port << endl;
    if (send(TCP_sockfd, serialized_msg.get(), 8, 0) < 0) {
        cerr << "Error sending CONNECT message: " << strerror(errno) << endl;
        close(TCP_sockfd);
        close(udp_sock);
        return 1;
    }
    cout << "Sent CONNECT message to Oracle Node." << endl;

    vector<tuple<char, uint32_t, uint32_t, int32_t>> neighbors;
    map<char, tuple<uint32_t, vector<pair<char, int32_t>>>> lsdb;
    char my_id = '\0';
    uint32_t my_seq = 0;
    bool have_my_id = false;
    time_t last_periodic = time(nullptr);

    while (true) {
        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(TCP_sockfd, &readfds);
        FD_SET(udp_sock, &readfds);
        int max_fd = max(TCP_sockfd, udp_sock) + 1;

        struct timeval tv{};
        tv.tv_sec = 30; // Increased timeout
        tv.tv_usec = 0;

        cout << "[DEBUG] Waiting for select..." << endl;
        int activity = select(max_fd, &readfds, nullptr, nullptr, &tv);
        time_t now = time(nullptr);

        if (activity < 0) {
            cerr << "Select error: " << strerror(errno) << endl;
            break;
        }

        cout << "[DEBUG] select returned " << activity << ", TCP ready: " << FD_ISSET(TCP_sockfd, &readfds)
             << ", UDP ready: " << FD_ISSET(udp_sock, &readfds) << endl;

        // Periodic tasks (every 15 seconds)
        if (now - last_periodic >= 15) {
            if (have_my_id && !neighbors.empty()) {
                my_seq++;
                vector<pair<char, int32_t>> my_links;
                for (const auto& [node, ip, port, cost] : neighbors) {
                    if (cost != 0) my_links.emplace_back(node, cost);
                }
                LSP lsp(my_id, my_seq, my_links);
                size_t lsa_size;
                auto lsa_buffer = lsp.serialize(lsa_size);
                cout << "[DEBUG] LSP buffer (hex): ";
                for (size_t i = 0; i < lsa_size; ++i) {
                    printf("%02x ", (unsigned char)lsa_buffer[i]);
                }
                cout << endl;
                cout << "[VN] Sending periodic LSP #" << my_seq << " for node '" << my_id << "'" << endl;
                for (const auto& [node, ip, port, cost] : neighbors) {
                    if (cost == 0) continue;
                    struct sockaddr_in neigh_addr{};
                    neigh_addr.sin_family = AF_INET;
                    neigh_addr.sin_addr.s_addr = ip;
                    neigh_addr.sin_port = port; // Use port directly
                    for (int i = 0; i < 2; ++i) {
                        int sent = sendto(udp_sock, lsa_buffer.get(), lsa_size, 0,
                                          (struct sockaddr*)&neigh_addr, sizeof(neigh_addr));
                        if (sent < 0) {
                            cerr << "[ERROR] Failed to send LSP to '" << node << "' at "
                                 << inet_ntoa(*(in_addr*)&ip) << ":" << ntohl(port)
                                 << ": " << strerror(errno) << endl;
                        } else {
                            cout << "[VN] Sent periodic LSP to '" << node << "' at "
                                 << inet_ntoa(*(in_addr*)&ip) << ":" << ntohl(port)
                                 << " (" << sent << " bytes)" << endl;
                        }
                    }
                }
                lsdb[my_id] = {my_seq, my_links};
            }
            print_graph(lsdb);
            last_periodic = now;
        }

        if (activity == 0) {
            cout << "[DEBUG] Select timeout" << endl;
            continue;
        }

        if (FD_ISSET(TCP_sockfd, &readfds)) {
            char buffer[1024];
            bzero(buffer, sizeof(buffer));
            int n = recv(TCP_sockfd, buffer, sizeof(buffer) - 1, 0);
            if (n <= 0) {
                cerr << "Oracle Node closed the connection: " << (n == 0 ? "closed" : strerror(errno)) << endl;
                break;
            }
            cout << "[TCP] Received LINK-STATE message (" << n << " bytes)" << endl;
            cout << "[DEBUG] Raw LINK-STATE data (hex): ";
            for (int i = 0; i < n; ++i) {
                printf("%02x ", (unsigned char)buffer[i]);
            }
            cout << endl;
            neighbors = parse_link_state(buffer, n);
            cout << "[DEBUG] Neighbors: ";
            for (const auto& [node, ip, port, cost] : neighbors) {
                cout << "'" << node << "' (" << inet_ntoa(*(in_addr*)&ip) << ":" << ntohl(port) << ", cost=" << cost << "), ";
            }
            cout << endl;

            if (!have_my_id) {
                for (const auto& [node, ip, port, cost] : neighbors) {
                    if (cost == 0) {
                        my_id = node;
                        have_my_id = true;
                        cout << "[VN] Identified myself as node '" << my_id << "'" << endl;
                        break;
                    }
                }
            }

            if (have_my_id && !neighbors.empty()) {
                my_seq++;
                vector<pair<char, int32_t>> my_links;
                for (const auto& [node, ip, port, cost] : neighbors) {
                    if (cost != 0) my_links.emplace_back(node, cost);
                }
                LSP lsp(my_id, my_seq, my_links);
                size_t lsa_size;
                auto lsa_buffer = lsp.serialize(lsa_size);
                cout << "[DEBUG] LSP buffer (hex): ";
                for (size_t i = 0; i < lsa_size; ++i) {
                    printf("%02x ", (unsigned char)lsa_buffer[i]);
                }
                cout << endl;
                cout << "[VN] Sending LSP #" << my_seq << " for node '" << my_id << "'" << endl;
                for (const auto& [node, ip, port, cost] : neighbors) {
                    if (cost == 0) continue;
                    struct sockaddr_in neigh_addr{};
                    neigh_addr.sin_family = AF_INET;
                    neigh_addr.sin_addr.s_addr = ip;
                    neigh_addr.sin_port = port; // Use port directly
                    for (int i = 0; i < 2; ++i) {
                        int sent = sendto(udp_sock, lsa_buffer.get(), lsa_size, 0,
                                          (struct sockaddr*)&neigh_addr, sizeof(neigh_addr));
                        if (sent < 0) {
                            cerr << "[ERROR] Failed to send LSP to '" << node << "' at "
                                 << inet_ntoa(*(in_addr*)&ip) << ":" << ntohl(port)
                                 << ": " << strerror(errno) << endl;
                        } else {
                            cout << "[VN] Sent LSP to '" << node << "' at "
                                 << inet_ntoa(*(in_addr*)&ip) << ":" << ntohl(port)
                                 << " (" << sent << " bytes)" << endl;
                        }
                    }
                }
                lsdb[my_id] = {my_seq, my_links};
            }
        }

        if (FD_ISSET(udp_sock, &readfds)) {
            cout << "#######################" << endl;
            char buffer[1024];
            struct sockaddr_in sender_addr{};
            socklen_t len = sizeof(sender_addr);
            int n = recvfrom(udp_sock, buffer, sizeof(buffer) - 1, 0,
                             (struct sockaddr*)&sender_addr, &len);
            if (n > 0) {
                cout << "[DEBUG] Received UDP data from " << inet_ntoa(sender_addr.sin_addr) << ":"
                     << ntohs(sender_addr.sin_port) << " (" << n << " bytes)" << endl;
                size_t pos = 0;
                char origin = buffer[pos++];
                uint32_t seq = ntohl(*(uint32_t*)&buffer[pos]); pos += 4;
                uint32_t count = ntohl(*(uint32_t*)&buffer[pos]); pos += 4;
                vector<pair<char, int32_t>> links;
                bool valid = (pos + count * 5 <= (size_t)n);
                for (uint32_t i = 0; i < count && valid; ++i) {
                    char neigh = buffer[pos++];
                    int32_t cost = ntohl(*(int32_t*)&buffer[pos]); pos += 4;
                    links.emplace_back(neigh, cost);
                }
                if (!valid) {
                    cout << "[VN] Invalid LSP - ignoring" << endl;
                    continue;
                }
                cout << "[VN] Received LSP from '" << origin << "' seq=" << seq << endl;

                bool should_flood = false;
                auto it = lsdb.find(origin);
                if (it == lsdb.end() || seq > get<0>(it->second)) {
                    lsdb[origin] = {seq, links};
                    should_flood = true;
                    cout << "[VN] Updated LSDB for '" << origin << "' (seq=" << seq << ")" << endl;
                }

                if (should_flood && have_my_id) {
                    uint32_t sender_ip = sender_addr.sin_addr.s_addr;
                    uint32_t sender_port_net = htonl(ntohs(sender_addr.sin_port));
                    char sender_id = '\0';
                    for (const auto& [node, ip, port, cost] : neighbors) {
                        if (ip == sender_ip && port == sender_port_net) {
                            sender_id = node;
                            break;
                        }
                    }
                    if (sender_id == '\0') {
                        cout << "[VN] Unknown sender - not flooding" << endl;
                        continue;
                    }
                    cout << "[VN] Flooding LSP to neighbors except '" << sender_id << "' and '" << origin << "'" << endl;
                    int flooded_count = 0;
                    for (const auto& [node, ip, port, cost] : neighbors) {
                        if (cost == 0 || node == sender_id || node == origin) continue;
                        struct sockaddr_in neigh_addr{};
                        neigh_addr.sin_family = AF_INET;
                        neigh_addr.sin_addr.s_addr = ip;
                        neigh_addr.sin_port = port; // Use port directly
                        for (int i = 0; i < 2; ++i) {
                            int sent = sendto(udp_sock, buffer, n, 0,
                                              (struct sockaddr*)&neigh_addr, sizeof(neigh_addr));
                            if (sent < 0) {
                                cerr << "[ERROR] Failed to flood LSP to '" << node << "' at "
                                     << inet_ntoa(*(in_addr*)&ip) << ":" << ntohl(port)
                                     << ": " << strerror(errno) << endl;
                            } else {
                                cout << "[VN] Flooded LSP to '" << node << "' at "
                                     << inet_ntoa(*(in_addr*)&ip) << ":" << ntohl(port)
                                     << " (" << sent << " bytes)" << endl;
                            }
                        }
                        flooded_count++;
                    }
                    cout << "[VN] Flooded LSP to " << flooded_count << " neighbors" << endl;
                }
            } else {
                cerr << "[ERROR] recvfrom failed: " << strerror(errno) << endl;
            }
        }
    }

    close(TCP_sockfd);
    close(udp_sock);
    return 0;
}