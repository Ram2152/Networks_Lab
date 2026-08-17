import java.net.*;
import java.io.*;
import java.util.Vector;

public class Tester {
    public static void main(String[] args) {
        if (args.length != 1) {
            System.out.println("Usage: java ON <config_file_path>");
            return;
        }

        String configFilePath = args[0];
        ON oracleNode = new ON(configFilePath, 5000);

        Vector<Vector<Integer>> distances_table = oracleNode.read_config_file();

        ServerSocket tcpSocket = oracleNode.open_TCP_socket();

        try {
            InetAddress boundAddr = tcpSocket.getInetAddress();
            String ip;
            if (boundAddr == null || boundAddr.isAnyLocalAddress()) {
                System.out.println("Socket bound to wildcard address.");
                // ServerSocket bound to all interfaces (0.0.0.0) — pick a host address
                InetAddress local = InetAddress.getLocalHost();
                ip = local.getHostAddress();
            } else {
                ip = boundAddr.getHostAddress();
            }
            System.out.println("Oracle Node listening on IP: " + ip + " Port: " + tcpSocket.getLocalPort());
        } catch (UnknownHostException e) {
            System.out.println("Unable to determine local IP address: " + e.getMessage());
        }

        // Store the accepted VN sockets in a vector if needed later
        Vector<Socket> vnSockets = new Vector<>();

        for (int i = 0; i < distances_table.size() ; i++) {
            Socket vnSocket = oracleNode.accept_VN_connection(tcpSocket);
            vnSockets.add(vnSocket);
            if (vnSocket != null) {
                System.out.println("Accepted connection from VN " + (char)('A' + i));
            } else {
                System.out.println("Failed to accept connection from VN " + (char)('A' + i));
            }

            // listen on a CONNECT message
            oracleNode.receive_CONNECT_message(vnSocket, i);
        }

        // Go through the accepted VN sockets and print the received CONNECT messages
        for (int i = 0; i < vnSockets.size(); i++) {
            Socket vnSocket = vnSockets.get(i);

            // Create the Link State Message for this node using the create LINKSTATE_message function
            LINK_STATE_Message lsMessage = oracleNode.create_LINKSTATE_message(i, distances_table);

            // send the LINKSTATE message to the VN
            oracleNode.send_LINKSTATE_message(vnSocket, lsMessage);
        }

        // Stay in a loop, waiting for these sockets to send CONNECT periodically. 
        // Also, keep checking if the config file has changed, and if so, update the distance table.

        long lastModified = new java.io.File(configFilePath).lastModified();

        while (true) {
            // 1) Check for config file changes
            long currentModified = new java.io.File(configFilePath).lastModified();
            if (currentModified != lastModified) {
                lastModified = currentModified;
                distances_table = oracleNode.read_config_file();
                System.out.println("Config file changed — reloaded distance table:");

                // Send updated LINKSTATE to all connected VNs
                for (int i = 0; i < vnSockets.size(); i++) {
                    Socket s = vnSockets.get(i);
                    if (s != null && s.isConnected() && !s.isClosed()) {
                        try {
                            LINK_STATE_Message lsMessage = oracleNode.create_LINKSTATE_message(i, distances_table);
                            oracleNode.send_LINKSTATE_message(s, lsMessage);
                        } catch (Exception e) {
                            System.out.println("Failed to send updated LINKSTATE to VN " + (char)('A' + i) + ": " + e.getMessage());
                        }
                    }
                }
            } else {
                System.out.println("No change in config file.");
            }

            // 3) Sleep briefly to avoid busy-waiting. Adjust interval as needed.
            try {
                Thread.sleep(20000);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                break;
            }
        }
    }
}