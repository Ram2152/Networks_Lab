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
#include <map>
#include <utility>
#include <iomanip>

using namespace std;

int connect_to_ON(const char* on_ip, const int on_port = 5000) {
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
        size_t total_size = 8;
        unique_ptr<char[]> buffer(new char[total_size]);

        memcpy(buffer.get(), &vn_ip, 4);
        memcpy(buffer.get() + 4, &vn_udp_port, 4);
        
        return buffer;
    }
};

vector<tuple<char, uint32_t, uint32_t, int32_t>> parse_link_state(char* msg, size_t msg_size) {
    vector<tuple<char, uint32_t, uint32_t, int32_t>> result;

    size_t pos = 0;
    while (pos < msg_size) {
        char node = msg[pos++];
        uint32_t ip;
        memcpy(&ip, &msg[pos], 4);
        pos += 4;
        uint32_t port;
        memcpy(&port, &msg[pos], 4);
        pos += 4;
        int32_t cost;
        memcpy(&cost, &msg[pos], 4);
        pos += 4;
        result.emplace_back(node, ip, port, cost);
    }

    return result;
}

void print_link_state(const vector<tuple<char, uint32_t, uint32_t, int32_t>>& ls) {
    cout << "LINK-STATE UPDATE: ";
    for (auto& [node, a, b, c] : ls) {
        if (c == 0) continue;
        cout << node << "=" << c << ",";
    }
    if (!ls.empty()) cout << "\b"; // Remove last comma
    cout << endl;
}

void print_lsa_message(const char* buffer, int n, const string& source) {
    cout << "=== RECEIVED LSA from " << source << " (size=" << n << ") ===" << endl;
    size_t pos = 0;
    char origin = buffer[pos++];
    uint32_t seq = ntohl(*(uint32_t*)&buffer[pos]);
    pos += 4;
    uint32_t count = ntohl(*(uint32_t*)&buffer[pos]);
    pos += 4;
    
    cout << "Origin ID: '" << origin << "', Sequence: " << seq << ", Link count: " << count << endl;
    cout << "Links: ";
    
    for (uint32_t i = 0; i < count && pos < (size_t)n; ++i) {
        char neigh = buffer[pos++];
        int32_t cost = ntohl(*(int32_t*)&buffer[pos]);
        pos += 4;
        cout << "'" << neigh << "'=" << cost;
        if (i < count - 1) cout << ", ";
    }
    cout << endl;
    cout << "=============================================" << endl;
}

int main(int argc, char *argv[]) {
    if (argc < 3) {
        cerr << "Usage: " << argv[0] << " <ON_IP_Address> <VN_UDP_Port>" << endl;
        return 1;
    }

    const char* on_ip = argv[1];
    const int own_udp_port = atoi(argv[2]);

    uint32_t vn_ip = determine_local_ip();

    // Create and bind UDP socket
    int udp_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (udp_sock < 0) {
        cerr << "Error opening UDP socket" << endl;
        return 1;
    }

    struct sockaddr_in my_addr{};
    my_addr.sin_family = AF_INET;
    my_addr.sin_port = htons(own_udp_port);
    my_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(udp_sock, (struct sockaddr*)&my_addr, sizeof(my_addr)) < 0) {
        cerr << "Error binding UDP socket to port " << own_udp_port << endl;
        close(udp_sock);
        return 1;
    }
    cout << "UDP socket bound to port " << own_udp_port << endl;

    int TCP_sockfd = connect_to_ON(on_ip);
    if (TCP_sockfd < 0) {
        close(udp_sock);
        return 1;
    }

    ConnectMsg connect_msg(vn_ip, htonl(own_udp_port));
    unique_ptr<char[]> serialized_msg = connect_msg.serialize();

    int n = send(TCP_sockfd, serialized_msg.get(), 8, 0);
    if (n < 0) {
        cerr << "Error writing to socket" << endl;
        close(TCP_sockfd);
        close(udp_sock);
        return 1;
    }
    cout << "Sent CONNECT message to Oracle Node." << endl;

    vector<tuple<char, uint32_t, uint32_t, int32_t>> link_state_info;
    vector<tuple<char, uint32_t, uint32_t, int32_t>> neighbors;
    map<char, tuple<uint32_t, vector<pair<char, int32_t>>>> lsdb;
    char my_id = '\0';
    uint32_t my_seq = 0;
    bool have_my_id = false;

    while (true) {
        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(TCP_sockfd, &readfds);
        FD_SET(udp_sock, &readfds);

        int max_fd = max(TCP_sockfd, udp_sock) + 1;

        struct timeval tv{};
        tv.tv_sec = 5;
        tv.tv_usec = 0;

        int activity = select(max_fd, &readfds, nullptr, nullptr, &tv);

        if (activity < 0) {
            cerr << "Select error." << endl;
            break;
        } else if (activity == 0) {
            continue;
        }

        if (FD_ISSET(TCP_sockfd, &readfds)) {
            cout << "[TCP] Received LINK-STATE from Oracle Node" << endl;
            char buffer[1024];
            bzero(buffer, sizeof(buffer));

            int n = recv(TCP_sockfd, buffer, sizeof(buffer) - 1, 0);
            if (n <= 0) {
                cerr << "Oracle Node closed the connection." << endl;
                break;
            }

            cout << "[TCP] LINK-STATE message size: " << n << " bytes" << endl;
            link_state_info = parse_link_state(buffer, n);
            print_link_state(link_state_info);

            if (!have_my_id) {
                for (const auto& entry : link_state_info) {
                    auto [node, ip, port, cost] = entry;
                    if (cost == 0) {
                        my_id = node;
                        have_my_id = true;
                        cout << "[VN] Identified myself as node '" << my_id << "'" << endl;
                        break;
                    }
                }
            }

            neighbors.clear();
            for (const auto& entry : link_state_info) {
                auto [node, ip, port, cost] = entry;
                if (cost == 0) continue;
                neighbors.emplace_back(node, ip, port, cost);
                cout << "[VN] Neighbor: '" << node << "' at " 
                     << inet_ntoa(*(in_addr*)&ip) << ":" << ntohl(port) 
                     << " cost=" << cost << endl;
            }

            if (have_my_id && !neighbors.empty()) {
                my_seq++;
                cout << "[VN] Generating LSA #" << my_seq << " for node '" << my_id << "'" << endl;
                
                vector<pair<char, int32_t>> my_links;
                for (const auto& [node, ip, port, cost] : neighbors) {
                    my_links.emplace_back(node, cost);
                }

                // Store in LSDB
                lsdb[my_id] = {my_seq, my_links};

                // Serialize LSA: [origin(1)][seq(4)][count(4)][neigh(1)+cost(4)]*n
                size_t lsa_size = 1 + 4 + 4 + my_links.size() * (1 + 4);
                unique_ptr<char[]> lsa_buffer(new char[lsa_size]);
                
                size_t pos = 0;
                lsa_buffer[pos++] = my_id;
                uint32_t seq_net = htonl(my_seq);
                memcpy(&lsa_buffer[pos], &seq_net, 4); pos += 4;
                uint32_t count_net = htonl(my_links.size());
                memcpy(&lsa_buffer[pos], &count_net, 4); pos += 4;
                
                for (const auto& [neigh, cost] : my_links) {
                    lsa_buffer[pos++] = neigh;
                    int32_t cost_net = htonl(cost);
                    memcpy(&lsa_buffer[pos], &cost_net, 4); pos += 4;
                }

                cout << "[VN] Sending LSA to " << neighbors.size() << " neighbors" << endl;
                for (const auto& [node, ip, port, cost] : neighbors) {
                    struct sockaddr_in neigh_addr{};
                    neigh_addr.sin_family = AF_INET;
                    neigh_addr.sin_addr.s_addr = ip;
                    neigh_addr.sin_port = htons(ntohl(port));
                    
                    int sent = sendto(udp_sock, lsa_buffer.get(), lsa_size, 0, 
                                    (struct sockaddr*)&neigh_addr, sizeof(neigh_addr));
                    if (sent > 0) {
                        cout << "[VN] Sent LSA to neighbor '" << node << "' (" 
                             << sent << " bytes)" << endl;
                    }
                }
            }
        }

        if (FD_ISSET(udp_sock, &readfds)) {
            char buffer[1024];
            struct sockaddr_in sender_addr{};
            socklen_t len = sizeof(sender_addr);
            
            int n = recvfrom(udp_sock, buffer, sizeof(buffer) - 1, 0, 
                           (struct sockaddr*)&sender_addr, &len);
            if (n > 0) {
                string source_info = string("UDP ")
                                   + inet_ntoa(sender_addr.sin_addr)
                                   + ":" + to_string(ntohs(sender_addr.sin_port));
                
                print_lsa_message(buffer, n, source_info);
                
                // Parse LSA
                size_t pos = 0;
                char origin = buffer[pos++];
                uint32_t seq = ntohl(*(uint32_t*)&buffer[pos]); pos += 4;
                uint32_t count = ntohl(*(uint32_t*)&buffer[pos]); pos += 4;
                
                vector<pair<char, int32_t>> links;
                bool valid = true;
                for (uint32_t i = 0; i < count && pos < (size_t)n && valid; ++i) {
                    if (pos + 4 > (size_t)n) {
                        valid = false;
                        break;
                    }
                    char neigh = buffer[pos++];
                    int32_t cost = ntohl(*(int32_t*)&buffer[pos]);
                    pos += 4;
                    links.emplace_back(neigh, cost);
                }
                
                if (!valid) {
                    cout << "[VN] Invalid LSA message - ignoring" << endl;
                    continue;
                }

                // Update LSDB and decide whether to flood
                bool should_flood = false;
                auto it = lsdb.find(origin);
                if (it == lsdb.end() || seq > get<0>(it->second)) {
                    lsdb[origin] = {seq, links};
                    should_flood = true;
                    cout << "[VN] Updated LSDB for '" << origin 
                         << "' (seq=" << seq << "), will flood" << endl;
                } else {
                    cout << "[VN] LSA seq " << seq << " <= stored seq " 
                         << get<0>(it->second) << " - ignoring" << endl;
                }

                if (should_flood) {
                    // Identify sender
                    uint32_t sender_ip = sender_addr.sin_addr.s_addr;
                    uint32_t sender_port_net = htonl(ntohs(sender_addr.sin_port));
                    char sender_id = '\0';
                    
                    for (const auto& entry : neighbors) {
                        auto [node, ip, port, cost] = entry;
                        if (ip == sender_ip && port == sender_port_net) {
                            sender_id = node;
                            break;
                        }
                    }
                    
                    if (sender_id == '\0') {
                        cout << "[VN] Received from unknown sender - not flooding" << endl;
                        continue;
                    }

                    cout << "[VN] Flooding LSA to neighbors except '" << sender_id 
                         << "' and '" << origin << "'" << endl;
                    
                    int flooded_count = 0;
                    for (const auto& entry : neighbors) {
                        auto [node, ip, port, cost] = entry;
                        if (node == sender_id || node == origin) continue;
                        
                        struct sockaddr_in neigh_addr{};
                        neigh_addr.sin_family = AF_INET;
                        neigh_addr.sin_addr.s_addr = ip;
                        neigh_addr.sin_port = htons(ntohl(port));
                        
                        int sent = sendto(udp_sock, buffer, n, 0, 
                                        (struct sockaddr*)&neigh_addr, sizeof(neigh_addr));
                        if (sent > 0) {
                            flooded_count++;
                            cout << "[VN] Flooded to '" << node << "' (" 
                                 << sent << " bytes)" << endl;
                        }
                    }
                    cout << "[VN] Flooded LSA to " << flooded_count << " neighbors" << endl;
                }
            }
        }
    }

    close(TCP_sockfd);
    close(udp_sock);
    return 0;
}