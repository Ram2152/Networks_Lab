import java.io.*;
import java.net.*;

class VirtualNode {
    private int ONport;

    public VirtualNode(int udpPort) {
        this.ONport = udpPort;
    }

    public void connectToOracleNode() {
        try (Socket socket = new Socket("0.0.0.0", ONport);
             PrintWriter out = new PrintWriter(socket.(), true);
             BufferedReader in = new BufferedReader(new InputStreamReader(socket.getInputStream()))) {

            // Send CONNECT message to Oracle Node
            out.println("VN sending message to ON");
        } catch (IOException e) {
            System.err.println("Error connecting to Oracle Node: " + e.getMessage());
        }
    }
}

public class Client {
    public static void main(String[] args) {
        VirtualNode vn = new VirtualNode(5000);
        vn.connectToOracleNode();
    }
}
