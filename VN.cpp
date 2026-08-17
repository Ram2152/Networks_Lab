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

using namespace std;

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

void print_link_state(const vector<tuple<char, uint32_t, uint32_t, int32_t>>& ls) {
    for (auto& [node, a, b, c] : ls) {
        if ( c == 0 ) continue; // Skip self-loop
        cout << node << "=" << c;
        cout << ",";
    }
    cout << "\b " << endl; // To remove the last comma
}

void print_graph(const map<char, tuple<uint32_t, vector<pair<char, int32_t>>>>& lsdb) {
    // cout << "CURRENT NETWORK GRAPH:" << endl;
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
    // cout << "END OF GRAPH" << endl;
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

    int TCP_sockfd = connect_to_ON(on_ip);
    if (TCP_sockfd < 0) {
        close(udp_sock);
        return 1;
    }

    ConnectMsg connect_msg(vn_ip, htonl(own_udp_port));
    unique_ptr<char[]> serialized_msg = connect_msg.serialize();
    if (send(TCP_sockfd, serialized_msg.get(), 8, 0) < 0) {
        cerr << "Error sending CONNECT message" << endl;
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
        fd_set readfds2;
        FD_ZERO(&readfds);
        FD_SET(TCP_sockfd, &readfds);
        FD_SET(udp_sock, &readfds);
        int max_fd = max(TCP_sockfd, udp_sock) + 1;

        struct timeval tv{};
        tv.tv_sec = 5;
        tv.tv_usec = 0;

        int activity = select(max_fd, &readfds, nullptr, nullptr, &tv);

        time_t now = time(nullptr);

        if (activity < 0) {
            cerr << "Select error." << endl;
            break;
        }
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
                // Print lsa_buffer in chara
                // for (size_t i = 0; i < lsa_size; ++i) {
                //     cout << hex << setw(2) << setfill('0') << (static_cast<int>(static_cast<unsigned char>(lsa_buffer[i]))) << " ";
                // }
                // cout << endl;
                // cout << "[VN] Sending periodic LSP #" << my_seq << " for node '" << my_id << "'" << endl;
                for (const auto& [node, ip, port, cost] : neighbors) { 
                    if (cost == 0) continue;
                    // Create and bind new UDP socket
                    struct sockaddr_in neigh_addr{};
                    neigh_addr.sin_family = AF_INET;
                    neigh_addr.sin_addr.s_addr = ip;
                    neigh_addr.sin_port = htons(port);
                    int sent = sendto(udp_sock, lsa_buffer.get(), lsa_size, 0,
                               (struct sockaddr*)&neigh_addr, sizeof(neigh_addr));
                    if (sent < 0) {
                        cerr << "[VN] Error sending periodic LSP to '" << node << "'" << endl;
                    } else {
                        // cout << "[VN] Sent periodic LSP to '" << node << "'" << endl;
                    }
                }
                lsdb[my_id] = {my_seq, my_links};
            }
            // Print only if you are 'A'
            if ( my_id == 'A' ) print_graph(lsdb);
            last_periodic = now;
        }

        if (activity == 0) continue;

        if (FD_ISSET(TCP_sockfd, &readfds)) {
            // cout << "========================= DEBUG ===========================" << endl;
            char buffer[1024];
            bzero(buffer, sizeof(buffer));
            int n = recv(TCP_sockfd, buffer, sizeof(buffer) - 1, 0);
            if (n <= 0) {
                cerr << "Oracle Node closed the connection." << endl;
                break;
            }
            // cout << "[TCP] Received LINK-STATE message (" << n << " bytes)" << endl;
            neighbors = parse_link_state(buffer, n);
            print_link_state(neighbors);

            if (!have_my_id) {
                for (const auto& [node, ip, port, cost] : neighbors) {
                    if (cost == 0) {
                        my_id = node;
                        have_my_id = true;
                        // cout << "[VN] Identified myself as node '" << my_id << "'" << endl;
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
                // cout << "[VN] Sending LSP #" << my_seq << " for node '" << my_id << "'" << endl;
                for (const auto& [node, ip, port, cost] : neighbors) {
                    if (cost == 0) continue;
                    struct sockaddr_in neigh_addr{};
                    neigh_addr.sin_family = AF_INET;
                    neigh_addr.sin_addr.s_addr = ip;
                    neigh_addr.sin_port = htons(port);
                    int sent = sendto(udp_sock, lsa_buffer.get(), lsa_size, 0,
                               (struct sockaddr*)&neigh_addr, sizeof(neigh_addr));
                    if (sent < 0) {
                        cerr << "[VN] Error sending periodic LSP to '" << node << "'" << endl;
                    } else {
                        // cout << "[VN] Sent periodic LSP to '" << node << "'" << endl;
                    }
                }
                lsdb[my_id] = {my_seq, my_links};
            }
        }

        // cout << "=================== DEBUG ===========================" << endl;

        if (FD_ISSET(udp_sock, &readfds)) {
            char buffer[1024];
            struct sockaddr_in sender_addr{};
            socklen_t len = sizeof(sender_addr);
            int n = recvfrom(udp_sock, buffer, sizeof(buffer) - 1, 0,
                             (struct sockaddr*)&sender_addr, &len);
            if (n > 0) {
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
                // cout << "[VN] Received LSP from '" << origin << "' seq=" << seq << endl;

                bool should_flood = false;
                auto it = lsdb.find(origin);
                if (it == lsdb.end() || seq > get<0>(it->second)) {
                    lsdb[origin] = {seq, links};
                    should_flood = true;
                    // cout << "[VN] Updated LSDB for '" << origin << "' (seq=" << seq << ")" << endl;
                }

                if (should_flood && have_my_id) {
                    uint32_t sender_ip = sender_addr.sin_addr.s_addr;
                    uint32_t sender_port_net = ntohs(sender_addr.sin_port);
                    // cout << "####" << sender_port_net << endl;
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
                    // cout << "[VN] Flooding LSP to neighbors except '" << sender_id << "' and '" << origin << "'" << endl;
                    int flooded_count = 0;
                    for (const auto& [node, ip, port, cost] : neighbors) {
                        if (cost == 0 || node == sender_id || node == origin) continue;
                        struct sockaddr_in neigh_addr{};
                        neigh_addr.sin_family = AF_INET;
                        neigh_addr.sin_addr.s_addr = ip;
                        neigh_addr.sin_port = htons(port);
                        for (int i = 0; i < 2; ++i) { // Send twice
                            sendto(udp_sock, buffer, n, 0,
                                   (struct sockaddr*)&neigh_addr, sizeof(neigh_addr));
                        }
                        flooded_count++;
                        // cout << "[VN] Flooded LSP to '" << node << "'" << endl;
                    }
                    // cout << "[VN] Flooded LSP to " << flooded_count << " neighbors" << endl;
                }
            }
        }
    }

    close(TCP_sockfd);
    close(udp_sock);
    return 0;
}