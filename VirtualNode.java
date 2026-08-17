import java.io.*;
import java.net.*;
import java.util.*;

class OracleTuple{
    String node_alphabet;
    String ip_address;
    int udp_port;
    int cost;

    public OracleTuple(String node_alphabet, String ip_address, int udp_port, int cost) {
        this.node_alphabet = node_alphabet;
        this.ip_address = ip_address;
        this.udp_port = udp_port;
        this.cost = cost;
    }

    @Override
    public String toString() {
        return node_alphabet + " = " + cost;
    }
}

class LSPacket{
    Character originID;
    int sequence_number;
    OracleTuple[] link_state;

    public LSPacket(int sequence_number, Character originID, OracleTuple[] link_state) {
        this.originID = originID;
        this.sequence_number = sequence_number;
        this.link_state = link_state;
    }
}

public class VirtualNode {
    
    private String IP_ADDRESS;
    private Character node_alphabet;
    private OracleTuple[] neighbor_info;

    private Socket socket = null;
    private DataInputStream in = null;
    private DataOutputStream out = null;

    private int UDP_PORT;
    private DatagramSocket udp_socket;

    private int sequence_number = 0;
    private boolean connected = false;
    
    private Map<Character, LSPEntry> topology_database = new HashMap<>();

    private boolean printed = false;

    class LSPEntry {
        int sequenceNumber;
        Map<Character, Integer> neighbors;
        
        public LSPEntry(int seqNum) {
            this.sequenceNumber = seqNum;
            this.neighbors = new HashMap<>();
        }
    }

    public VirtualNode(String my_ip, String oracle_addr, int port, int udp_port){
        this.IP_ADDRESS = my_ip;
        
        int maxRetries = 10;
        int retryDelay = 2000;
        
        for (int attempt = 1; attempt <= maxRetries; attempt++) {
            try {
                this.socket = new Socket(oracle_addr, port);
                System.out.println("Connected to oracle at " + oracle_addr + ":" + port);

                this.udp_socket = new DatagramSocket(udp_port);
                this.UDP_PORT = udp_port;
                
                System.out.println("UDP socket created on port " + udp_port);

                this.in = new DataInputStream(socket.getInputStream());
                this.out = new DataOutputStream(socket.getOutputStream());
                
                System.out.println("Sending IP address and UDP port to oracle...");
                String[] ipParts = this.IP_ADDRESS.split("\\.");
                for (String part : ipParts) {
                    out.writeByte(Integer.parseInt(part));
                }
                out.writeInt(this.UDP_PORT);
                out.flush(); 

                System.out.println("Sent: (" + this.IP_ADDRESS + ", " + this.UDP_PORT + ")");
                
                this.connected = true;

                return;
            }
            catch (UnknownHostException u) {
                System.out.println("Unknown host: " + u);
                this.connected = false;
                return;
            }
            catch (IOException i) {
                if (attempt < maxRetries) {
                    System.out.println("Connection attempt " + attempt + " failed. Retrying in " + retryDelay + "ms...");
                    try {
                        Thread.sleep(retryDelay);
                    } catch (InterruptedException e) {
                        Thread.currentThread().interrupt();
                    }
                } else {
                    System.out.println("IO Exception after " + maxRetries + " attempts: " + i);
                    this.connected = false;
                }
            }
        }
    }
    
    public boolean isConnected() {
        return connected;
    }

    public void updateNeighbors(){
        try{
            if (this.in.available() <= 0) {
                return;
            }
            
            int available_bytes = in.available();

            // 13 bytes: 1 (char) + 4 (IP) + 4 (UDP port) + 4 (cost)
            int num_tuples = available_bytes / 13;

            List<OracleTuple> temp_neighbors = new ArrayList<>();
            
            for (int i = 0; i < num_tuples; i++) {
                char node_alphabet = (char) in.readByte();
                
                byte[] ip_bytes = new byte[4];
                in.readFully(ip_bytes);
                String ip_address = (ip_bytes[0] & 0xFF) + "." +
                                (ip_bytes[1] & 0xFF) + "." +
                                (ip_bytes[2] & 0xFF) + "." +
                                (ip_bytes[3] & 0xFF);
                
                int udp_port = in.readInt();
                int cost = in.readInt();
                
                // add to neighbors only if its not the same node
                if (cost == 0) {
                    this.node_alphabet = node_alphabet;
                } else {
                    temp_neighbors.add(new OracleTuple(
                        String.valueOf(node_alphabet), ip_address, udp_port, cost
                    ));
                }
            }

            // push update to later in case of exceptions
            this.neighbor_info = new OracleTuple[temp_neighbors.size()];
            for (int i = 0; i < temp_neighbors.size(); i++) {
                this.neighbor_info[i] = temp_neighbors.get(i);
            }
            
        } catch (IOException e) {
            System.out.println("ERROR in updateNeighbors: " + e);
            e.printStackTrace();
        } catch (Exception e) {
            System.out.println("ERROR: " + e);
            e.printStackTrace();
        }
    }

    public void printNeighbors(){
        System.out.println("Neighbors:");
        if (neighbor_info == null) {
            System.out.println("(none)");
            return;
        }
        System.out.print(this.node_alphabet + " = " + "0, ");
        for (OracleTuple tuple : neighbor_info) {
            if (tuple != null) {
                System.out.print(tuple.toString());
                if (tuple != neighbor_info[neighbor_info.length - 1]) System.out.print(", ");
            }
        }
        System.out.println();
    }

    public void checkUpdate(){
        if (!connected) return;
        
        try {
            // in here is the input stream from oracle - checks if oracle sent neighbor data
            if (this.in.available() > 0) {
                updateNeighbors();
                this.sequence_number++; // to send LSPs with new seq number
                addMyNeighborsToTopology();
                sendLSMsgs();
                printNeighbors();
                this.printed = false;
            }
            
            receiveLSMsgs();

        } catch (IOException e) {
            System.out.println("Error checking for updates: " + e);
        }
    }

    public void sendLSMsgs(){
        if (!connected || neighbor_info == null) {
            return;
        }
        try {
            ByteArrayOutputStream baos = new ByteArrayOutputStream();
            DataOutputStream dos = new DataOutputStream(baos);
            
            // Making the LS packet 
            // Packet format is: char(1 byte) int (4 byte) neighbor count (4 bytes)  
            dos.writeByte(this.node_alphabet);
            dos.writeInt(this.sequence_number);
            
            int neighbor_count = 0;
            for (OracleTuple neighbor : this.neighbor_info) {
                if (neighbor != null) neighbor_count++;
            }
            dos.writeInt(neighbor_count);

            for (OracleTuple neighbor : this.neighbor_info) {
                if (neighbor != null) {

                    // each tuple is 13 bytes
                    dos.writeByte(neighbor.node_alphabet.charAt(0));
                    
                    String[] ip_parts = neighbor.ip_address.split("\\.");
                    for (String part : ip_parts) {
                        dos.writeByte(Integer.parseInt(part));
                    }
                    
                    dos.writeInt(neighbor.udp_port);
                    dos.writeInt(neighbor.cost);
                }
            }
            
            dos.flush();
            byte[] message_bytes = baos.toByteArray();
            
            for (OracleTuple neighbor : this.neighbor_info) {
                if (neighbor != null) {
                    try {
                        InetAddress neighbor_address = InetAddress.getByName(neighbor.ip_address);
                        DatagramPacket packet = new DatagramPacket(
                            message_bytes, 
                            message_bytes.length, 
                            neighbor_address, 
                            neighbor.udp_port
                        );
                        udp_socket.send(packet);
                        udp_socket.send(packet); // for added robustness
                        
                    } catch (IOException e) {
                        System.out.println("Error sending LS packet to " + neighbor.node_alphabet + ": " + e);
                    }
                }
            }
            
        } catch (IOException e) {
            System.out.println("ERROR creating LSP: " + e);
            e.printStackTrace();
        }
    }

    public void receiveLSMsgs() {
        if (!connected || udp_socket == null) {
            return;
        }
        
        try {
            // Set a short timeout to avoid blocking indefinitely
            udp_socket.setSoTimeout(1);
            
            while (true) {

                // the msgs won't cross 2048 bytes
                byte[] buffer = new byte[2048];
                DatagramPacket packet = new DatagramPacket(buffer, buffer.length);
                
                try {
                    udp_socket.receive(packet);
                    
                    ByteArrayInputStream bais = new ByteArrayInputStream(packet.getData(), 0, packet.getLength());
                    DataInputStream dis = new DataInputStream(bais);

                    char origin_id = (char) dis.readByte();
                    int seq_num = dis.readInt();
                    int num_neighbors = dis.readInt();
                    
                    boolean is_new = false;
                    if (!topology_database.containsKey(origin_id)) {
                        is_new = true;
                    } else if (topology_database.get(origin_id).sequenceNumber < seq_num) {
                        is_new = true;
                    }

                    if (!is_new) {
                        continue;
                    }

                    LSPEntry entry = new LSPEntry(seq_num);

                    for (int i = 0; i < num_neighbors; i++) {
                        char node_alphabet = (char) dis.readByte();
                        
                        byte[] ip_bytes = new byte[4];
                        dis.readFully(ip_bytes);

                        int udp_port = dis.readInt();
                        int cost = dis.readInt();

                        entry.neighbors.put(node_alphabet, cost);
                    }

                    topology_database.put(origin_id, entry);

                    // after processing, send it all your neighbors
                    forwardLSP(packet.getData(), packet.getLength());
                    
                } catch (SocketTimeoutException e) {
                    break;
                }
            }
            
        } catch (IOException e) {
            System.out.println("Error receiving LSP: " + e);
        }
    }

    private void forwardLSP(byte[] lsp_data, int length) {
        if (neighbor_info == null) return;
        
        for (OracleTuple neighbor : neighbor_info) {
            if (neighbor != null) {
                try {
                    InetAddress neighbor_addr = InetAddress.getByName(neighbor.ip_address);
                    DatagramPacket packet = new DatagramPacket(
                        lsp_data, length, neighbor_addr, neighbor.udp_port
                    );
                    udp_socket.send(packet);
                    
                } catch (IOException e) {
                    System.out.println("Error forwarding to " + neighbor.node_alphabet + ": " + e);
                }
            }
        }
    }

    private void addMyNeighborsToTopology() {
        if (node_alphabet == null || neighbor_info == null) {
            return;
        }
        
        LSPEntry myEntry = new LSPEntry(this.sequence_number);
        for (OracleTuple neighbor : neighbor_info) {
            if (neighbor != null) {
                myEntry.neighbors.put(neighbor.node_alphabet.charAt(0), neighbor.cost);
            }
        }
        topology_database.put(node_alphabet, myEntry);
    }

    public void printTopology() {
        if (topology_database.isEmpty()) {
            System.out.println("Topology is empty.");
            return;
        }
        
        System.out.println("\n========== Network Topology (Adjacency Matrix) ==========");
        
        Set<Character> all_nodes = new TreeSet<>();
        for (Map.Entry<Character, LSPEntry> entry : topology_database.entrySet()) {
            all_nodes.add(entry.getKey());
            all_nodes.addAll(entry.getValue().neighbors.keySet());
        }
        
        System.out.print("  ");
        for (Character node : all_nodes) {
            System.out.print(node + "\t");
        }
        System.out.println();

        for (Character row : all_nodes) {
            System.out.print(row + " ");
            
            if (topology_database.containsKey(row)) {
                LSPEntry lsp = topology_database.get(row);
                for (Character col : all_nodes) {
                    if (row.equals(col)) {
                        System.out.print("0\t");
                    } else if (lsp.neighbors.containsKey(col)) {
                        System.out.print(lsp.neighbors.get(col) + "\t");
                    } else {
                        System.out.print("-1\t");
                    }
                }
            } else {
                for (Character col : all_nodes) {
                    System.out.print("-1\t");
                }
            }
            System.out.println();
        }
        
        System.out.println("======================================\n");
    }

    public void cleanup() {
        try {
            if (socket != null) socket.close();
            if (udp_socket != null) udp_socket.close();
            if (in != null) in.close();
            if (out != null) out.close();
            System.out.println("Closed all sockets.");
        } catch (IOException e) {
            System.out.println("Error during cleanup: " + e);
        }
    }

    public static void main(String[] args) {
        if (args.length < 4) {
            System.out.println("Usage: java VirtualNode <VN_IP_ADDRESS> <ORACLE_IP_ADDRESS> <ON_PORT> <UDP_PORT>");
            return;
        }

        String oracle_addr = args[1];
        String IP_ADDRESS = args[0];
        int PORT = Integer.parseInt(args[2]);
        int UDP_PORT = Integer.parseInt(args[3]);

        VirtualNode VN = new VirtualNode(IP_ADDRESS, oracle_addr, PORT, UDP_PORT);

        if (!VN.isConnected()) {
            return;
        }

        Runtime.getRuntime().addShutdownHook(new Thread() {
            @Override
            public void run() {
                VN.cleanup();
            }
        });

        while (true) {
            VN.checkUpdate();
            try {
                Thread.sleep(2000);
            } catch (InterruptedException e) {
                System.out.println("Interrupted: " + e);
                break;
            }
            VN.printTopology();
        }
        VN.cleanup();
    }
}