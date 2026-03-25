#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <fcntl.h>
#include <time.h>
#include <errno.h>

#define UDP_IP "127.0.0.1"
#define UDP_PORT 5005
#define MAX_PPS 100

// Helper function to get current time in seconds as a double
double get_time()
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return tv.tv_sec + (tv.tv_usec / 1000000.0);
}

int main()
{
    int sockfd;
    struct sockaddr_in servaddr, cliaddr;
    char buffer[1024];
    const char *ack_msg = "ACK";

    // Seed the random number generator
    srand(time(NULL));

    // Create socket file descriptor
    if ((sockfd = socket(AF_INET, SOCK_DGRAM, 0)) < 0)
    {
        perror("socket creation failed");
        exit(EXIT_FAILURE);
    }

    memset(&servaddr, 0, sizeof(servaddr));
    memset(&cliaddr, 0, sizeof(cliaddr));

    // Fill server information
    servaddr.sin_family = AF_INET; // IPv4
    servaddr.sin_addr.s_addr = inet_addr(UDP_IP);
    servaddr.sin_port = htons(UDP_PORT);

    // Bind the socket with the server address
    if (bind(sockfd, (const struct sockaddr *)&servaddr, sizeof(servaddr)) < 0)
    {
        perror("bind failed");
        exit(EXIT_FAILURE);
    }

    // Set the socket to non-blocking mode (mimics Python's sock.setblocking(False))
    int flags = fcntl(sockfd, F_GETFL, 0);
    fcntl(sockfd, F_SETFL, flags | O_NONBLOCK);

    printf("Sink started at %s:%d. Bottleneck: %d PPS\n", UDP_IP, UDP_PORT, MAX_PPS);

    int packets_received_window = 0;
    double start_time = get_time();

    while (1)
    {
        socklen_t len = sizeof(cliaddr);
        int n = recvfrom(sockfd, buffer, sizeof(buffer), 0, (struct sockaddr *)&cliaddr, &len);

        if (n >= 0)
        {
            packets_received_window++;

            int drop_packet = 0;

            // Simulate Congestion Drop
            // If we are over capacity, 70% chance to drop (ignore) the packet
            if (packets_received_window > MAX_PPS)
            {
                double r = (double)rand() / RAND_MAX;
                if (r < 0.7)
                {
                    drop_packet = 1;
                }
            }

            // Send an ACK (Acknowledgment) back to the client if not dropped
            if (!drop_packet)
            {
                sendto(sockfd, ack_msg, strlen(ack_msg), 0, (const struct sockaddr *)&cliaddr, len);
            }
        }
        else
        {
            // Ignore expected non-blocking errors (EAGAIN/EWOULDBLOCK)
            if (errno != EWOULDBLOCK && errno != EAGAIN)
            {
                perror("recvfrom error");
            }
        }

        // Reset counter every second
        if (get_time() - start_time > 1.0)
        {
            printf("Current Throughput: %d pkts/sec\n", packets_received_window);
            packets_received_window = 0;
            start_time = get_time();
        }

        // Add a tiny sleep to prevent the non-blocking loop from maxing out 100% of a CPU core
        // Python's interpreter overhead naturally slows it down, but C will spin fiercely.
        usleep(100);
    }

    close(sockfd);
    return 0;
}