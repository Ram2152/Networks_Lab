import java.io.*;
import java.net.*;
import java.util.Vector;
import java.util.Map;
import java.util.HashMap;
import java.util.Collections;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Arrays;

class LINK_STATE_Tuple {
    char nodeAlphabet;
    int ipAddress; // Stored as an integer
    int udpPort;
    int cost;

    public LINK_STATE_Tuple(char nodeAlphabet, int ipAddress, int udpPort, int cost) {
        this.nodeAlphabet = nodeAlphabet;
        this.ipAddress = ipAddress;
        this.udpPort = udpPort;
        this.cost = cost;
    }

    public byte[] toByteArray() {
        ByteBuffer buffer = ByteBuffer.allocate(13).order(ByteOrder.LITTLE_ENDIAN); // 1 byte for char, 4 bytes for IP, 4 bytes for UDP port, 4 bytes for cost
        buffer.put((byte) nodeAlphabet);
        buffer.put((byte) (ipAddress >> 24));
        buffer.put((byte) (ipAddress >> 16));
        buffer.put((byte) (ipAddress >> 8));
        buffer.put((byte) ipAddress);
        buffer.putInt(udpPort);
        buffer.putInt(cost);
        return buffer.array();
    }
}

/*
 * In the ON-to-VN direction, there is only one type of message called LINK-STATE whose
body will specify a list of tuples. Like earlier, use binary format, not strings in the message body.
a) Each tuple will be (NodeAlphabet, IPAddress, UDPPort, Cost).
b) Exactly one tuple in this message will have zero cost, which will specify the alphabet mapping of a VN
c) All other tuples will correspond to the neighbours of that VN
d) For example, in the example network, the LINK-STATE message from ON to virtual
node E will specify the three tuples (C, 10.0.0.2, 5000, 1), (D, 10.0.0.2, 5001, 7), (E,
10.0.0.2, 5002, 0)
 */

class LINK_STATE_Message {
    Vector<LINK_STATE_Tuple> tuples;

    public LINK_STATE_Message() {
        this.tuples = new Vector<>();
    }

    public void addTuple(LINK_STATE_Tuple tuple) {
        tuples.add(tuple);
    }

    public byte[] toByteArray() {
        ByteBuffer buffer = ByteBuffer.allocate(tuples.size() * 13).order(ByteOrder.LITTLE_ENDIAN); // Each tuple is 13 bytes
        for (LINK_STATE_Tuple tuple : tuples) {
            buffer.put(tuple.toByteArray());
        }
        return buffer.array();
    }

    // Add a function that can print the message in a readable format
    @Override
    public String toString() {
        StringBuilder sb = new StringBuilder();
        for (LINK_STATE_Tuple tuple : tuples) {
            sb.append(String.format("(%c, %d, %d, %d) ", tuple.nodeAlphabet, tuple.ipAddress, tuple.udpPort, tuple.cost));
        }
        return sb.toString();
    }
}

public class ON {
    int on_port;
    String config_file_path; 

    Map<Integer, Integer> vns_ip_map; // Map of VN ID to VN IP
    Map<Integer, Integer> vns_udpport_map; // Map of VN ID to VN UDP Port

    public ON(String configFilePath, int port) {
        this.on_port = port;
        this.config_file_path = configFilePath;
        this.vns_ip_map = new HashMap<>();
        this.vns_udpport_map = new HashMap<>();
    }

    public Vector<Vector<Integer>> read_config_file() {
        System.out.println("Reading config file: " + config_file_path);

        Vector<Vector<Integer>> triangle = new Vector<>();

        try (BufferedReader br = new BufferedReader(new FileReader(config_file_path))) {
            String line;
            while ((line = br.readLine()) != null) {
                line = line.trim();
                if (line.isEmpty() || line.startsWith("#")) {
                    continue; // Skip comments and empty lines
                }

                String[] costs = line.split("\\s+");
                Vector<Integer> row = new Vector<>();
                for (String cost : costs) {
                    row.add(Integer.parseInt(cost));
                }
                triangle.add(row);
            }
        } catch (IOException e) {
            System.err.println("Error reading config file: " + e.getMessage());
        }

        Vector<Vector<Integer>> fullDistances = new Vector<>();
        int n = triangle.size() + 1;
        for (int i = 0; i < n; i++) {
            Vector<Integer> fullRow = new Vector<>(Collections.nCopies(n, -1));
            for (int j = 0; j < n; j++) {
                if (i == j) {
                    fullRow.set(j, -1);
                } else if (i < j) {
                    fullRow.set(j, triangle.get(i).get(j - i - 1));
                } else {
                    fullRow.set(j, triangle.get(j).get(i - j - 1));
                }
            }
            fullDistances.add(fullRow);
        }

        System.out.println("Distance Table:");
        for (Vector<Integer> row : fullDistances) {
            System.out.println(row);
        }

        return fullDistances;
    }

    public ServerSocket open_TCP_socket() {
        // open a TCP socket
        try {
            String bindIp = "172.28.150.190";
            InetAddress bindAddr = InetAddress.getByName(bindIp);
            ServerSocket serverSocket = new ServerSocket(on_port, 50, bindAddr);
            return serverSocket;
        } catch (IOException e) {
            System.err.println("Error opening TCP socket: " + e.getMessage());
            return null;
        }
    }

    public Socket accept_VN_connection(ServerSocket tcpSocket) {
        // listen for incoming connections from VNs on TCP port 5000 on tcpSocket
        try {
            Socket vnSocket = tcpSocket.accept();
            return vnSocket;
        } catch (IOException e) {
            System.err.println("Error accepting VN connection: " + e.getMessage());
            return null;
        }
    }

    public void receive_CONNECT_message(Socket vnSocket, int nodeId) {
        // receive the CONNECT message from the VN on vnSocket
        try {
            InputStream input = vnSocket.getInputStream();
            byte[] buffer = new byte[8]; // Assuming CONNECT message is 8 bytes
            int bytesRead = input.read(buffer);
            if (bytesRead == 8) {
                int vn_ip = ByteBuffer.wrap(buffer, 0, 4).getInt();
                int vn_udp_port = ByteBuffer.wrap(buffer, 4, 4).getInt();

                String ipString = String.format("%d.%d.%d.%d", (vn_ip >>> 24) & 0xFF, (vn_ip >>> 16) & 0xFF, (vn_ip >>> 8) & 0xFF, vn_ip & 0xFF);
                System.out.println("Received CONNECT message from VN with IP: " + ipString + " and UDP Port: " + vn_udp_port);

                vns_ip_map.put(nodeId, vn_ip);
                vns_udpport_map.put(nodeId, vn_udp_port);
            } else {
                System.err.println("Incomplete CONNECT message received."); 
            }
        } catch (IOException e) {
            System.err.println("Error receiving CONNECT message: " + e.getMessage());
        }
    }

    public LINK_STATE_Message create_LINKSTATE_message(int nodeId, Vector<Vector<Integer>> fullDistances) {
        // Create the LINK-STATE message for a given VN using the id and the full distance table
        LINK_STATE_Message linkStateMessage = new LINK_STATE_Message();

        int n = fullDistances.size();
        for (int i = 0; i < n; i++) {
            int cost = fullDistances.get(nodeId).get(i);
            if (cost != -1 || i == nodeId) { // Include only neighbours and self
                char nodeAlphabet = (char) ('A' + i);
                int ipAddress = vns_ip_map.getOrDefault(i, -1); // Default to -1 if not found
                int udpPort = vns_udpport_map.getOrDefault(i, -1); // Default to -1 if not found
                if (i == nodeId) {
                    cost = 0; // Cost to self is zero
                }
                LINK_STATE_Tuple tuple = new LINK_STATE_Tuple(nodeAlphabet, ipAddress, udpPort, cost);
                linkStateMessage.addTuple(tuple);
            }
        }

        return linkStateMessage;
    }

    public void send_LINKSTATE_message(Socket vnSocket, LINK_STATE_Message linkStateMessage) {
        // send the LINK-STATE message to the VN
        try {
            OutputStream output = vnSocket.getOutputStream();
            byte[] messageBytes = linkStateMessage.toByteArray();
            output.write(messageBytes);
            output.flush();
            
            StringBuilder sb = new StringBuilder();
            for (byte b : messageBytes) {
                sb.append(String.format("%02X ", b));
            }

            System.out.println("Sent LINK-STATE message: " + linkStateMessage + " as " + sb.toString());
        } catch (IOException e) {
            System.err.println("Error sending LINK-STATE message: " + e.getMessage());
        }
    }
}