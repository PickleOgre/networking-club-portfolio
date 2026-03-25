#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <math.h>

#define SERVER_PORT 5005

// Macros for max and min
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define MIN(a, b) ((a) < (b) ? (a) : (b))

// Helper function to get current time in seconds as a double
double get_time()
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return tv.tv_sec + (tv.tv_usec / 1000000.0);
}

// ============================================================================
// ============================================================================
//                       STUDENT WORKSPACE BEGINS HERE
//
// INSTRUCTIONS:
// 1. Review the existing algorithms below (Tahoe, Reno, Vegas, Cubic).
// 2. Modify the 'update_window_custom' function to create your own algorithm.
// 3. DO NOT modify any code below the "END OF STUDENT WORKSPACE" banner.
// ============================================================================
// ============================================================================

// Global State Variables
double window_size = 1.0;
double ssthresh = 64.0; // Initial high threshold

double base_rtt = INFINITY; // The fastest time we've ever seen
double alpha = 1.0;         // Lower threshold
double beta = 3.0;          // Upper threshold

double w_max = 0.0; // Maximum window size before last loss
double time_last_loss = 0.0;

// --- Congestion Control Algorithms ---

void update_window(int success)
{
    if (success)
    {
        window_size += 1.0; // Additive Increase
    }
    else
    {
        window_size *= 0.5; // Multiplicative Decrease
    }
    window_size = MAX(1.0, window_size);
}

void update_window_tahoe(int success)
{
    if (success)
    {
        if (window_size < ssthresh)
        {
            // Slow Start Phase: Exponential growth
            window_size *= 2.0;
        }
        else
        {
            // Congestion Avoidance Phase: Linear growth
            window_size += 1.0;
        }
    }
    else
    {
        // Packet Lost! Set threshold to half the current window
        ssthresh = MAX(window_size / 2.0, 2.0);
        // Tahoe punishes hard: drop back to 1
        window_size = 1.0;
    }
}

void update_window_reno(int success)
{
    if (success)
    {
        if (window_size < ssthresh)
        {
            window_size *= 2.0; // Slow Start
        }
        else
        {
            window_size += 1.0; // Congestion Avoidance
        }
    }
    else
    {
        // Packet Lost!
        ssthresh = MAX(window_size / 2.0, 2.0);
        // Reno is gentler: just cut the window in half
        window_size = ssthresh;
    }
}

void update_window_vegas(int success, double current_rtt)
{
    if (!success)
    {
        // If actual loss occurs, back off like normal
        window_size *= 0.5;
        window_size = MAX(1.0, window_size);
        return;
    }

    // Keep track of the fastest route
    base_rtt = MIN(base_rtt, current_rtt);

    // Calculate how much data is stuck in the router's queue
    double expected_throughput = window_size / base_rtt;
    double actual_throughput = window_size / current_rtt;
    double queue_diff = (expected_throughput - actual_throughput) * base_rtt;

    // Adjust window based on delay, BEFORE loss happens
    if (queue_diff < alpha)
    {
        window_size += 1.0; // Route is clear, speed up
    }
    else if (queue_diff > beta)
    {
        window_size -= 1.0; // Buffers are filling up, slow down
        window_size = MAX(1.0, window_size);
    }
    // If it's between alpha and beta, keep window_size exactly the same!
}

void update_window_cubic(int success)
{
    if (success)
    {
        // Calculate time since last loss in seconds
        double t = get_time() - time_last_loss;

        // If we are far below the old max, grow fast
        if (window_size < (w_max * 0.9))
        {
            window_size += 2.0;
        }
        // If we are close to the old max, grow very slowly (flatten out)
        else if (window_size < w_max)
        {
            window_size += 0.2;
        }
        // If we surpassed the old max, start growing aggressively again
        else
        {
            window_size += (t * 0.5);
        }
    }
    else
    {
        // Packet Lost!
        w_max = window_size;
        // Cubic typically reduces by 30% (0.7) instead of 50% (0.5)
        window_size *= 0.7;
        window_size = MAX(1.0, window_size);
        time_last_loss = get_time();
    }
}

void update_window_custom(int success, double current_rtt)
{
    if (!success)
    {
        // If actual loss occurs, back off like normal
        window_size *= 0.5;
        window_size = MAX(1.0, window_size);
        return;
    }

    // Keep track of the fastest route
    base_rtt = MIN(base_rtt, current_rtt);

    // Calculate how much data is stuck in the router's queue
    double expected_throughput = window_size / base_rtt;
    double actual_throughput = window_size / current_rtt;
    double queue_diff = (expected_throughput - actual_throughput) * base_rtt;

    // Adjust window based on delay, BEFORE loss happens
    if (queue_diff < alpha)
    {
        window_size += 1.0; // Route is clear, speed up
    }
    else if (queue_diff > beta)
    {
        window_size -= 1.0; // Buffers are filling up, slow down
        window_size = MAX(1.0, window_size);
    }
    // If it's between alpha and beta, keep window_size exactly the same!
}

// ============================================================================
// ============================================================================
//                       END OF STUDENT WORKSPACE
//               (Do not edit anything below this line)
// ============================================================================
// ============================================================================
// 1. Update the struct to hold throughput data
typedef struct
{
    const char *name;
    double peak_window;
    double post_drop_window;
    double recovery_speed;
    double avg_throughput; // New field
} TestResult;

// 2. Update the benchmark function to calculate throughput
TestResult execute_single_algo_benchmark(int sockfd, struct sockaddr_in servaddr, int algo, const char *algo_name)
{
    TestResult result;
    char buffer[1024];
    const char *data_packet = "DATA_PACKET";

    window_size = 1.0;
    ssthresh = 64.0;
    base_rtt = INFINITY;
    w_max = 0.0;
    time_last_loss = get_time();

    result.name = algo_name;
    result.peak_window = 0.0;
    result.post_drop_window = 0.0;
    result.recovery_speed = 0.0;

    int total_packets_sent = 0;
    double start_bench_time = get_time();
    int has_dropped = 0;
    int recovery_steps = 0;

    printf("\n--- Running %s ---\n", algo_name);

    for (int iter = 1; iter <= 40; iter++)
    {
        int success = 1;
        double rtt = 0.0;
        int packets_this_iter = 0;

        for (int i = 0; i < (int)window_size; i++)
        {
            double start_time = get_time();
            sendto(sockfd, data_packet, strlen(data_packet), 0,
                   (const struct sockaddr *)&servaddr, sizeof(servaddr));

            socklen_t len = sizeof(servaddr);
            int n = recvfrom(sockfd, buffer, sizeof(buffer), 0,
                             (struct sockaddr *)&servaddr, &len);

            if (n < 0)
            {
                success = 0;
                break;
            }
            rtt = get_time() - start_time;
            packets_this_iter++;
        }

        total_packets_sent += packets_this_iter;

        // Artificial drop logic remains the same...
        if (iter == 25 && has_dropped == 0)
            success = 0;

        if (!success && !has_dropped)
        {
            result.peak_window = window_size;
            has_dropped = 1;
        }

        // Apply chosen algorithm (switch case remains the same)
        switch (algo)
        {
        case 1:
            update_window(success);
            break;
        case 2:
            update_window_tahoe(success);
            break;
        case 3:
            update_window_reno(success);
            break;
        case 4:
            update_window_vegas(success, (rtt > 0 ? rtt : 0.01));
            break;
        case 5:
            update_window_cubic(success);
            break;
        case 6:
            update_window_custom(success, (rtt > 0 ? rtt : 0.01));
            break;
        }

        if (!success && has_dropped == 1 && recovery_steps == 0)
        {
            result.post_drop_window = window_size;
        }
        else if (has_dropped && success && recovery_steps < 5)
        {
            recovery_steps++;
            if (recovery_steps == 5)
            {
                result.recovery_speed = (window_size - result.post_drop_window) / 5.0;
            }
        }

        printf("Iter %2d | Win: %6.2f | ", iter, window_size);
        for (int i = 0; i < (int)window_size && i < 50; i++)
            printf("█");
        printf("\n");

        usleep(50000);
    }

    // Calculate throughput: total successful packets / total time
    double end_bench_time = get_time();
    result.avg_throughput = total_packets_sent / (end_bench_time - start_bench_time);

    return result;
}

// 3. Update the table print function
void print_benchmark_table(TestResult *results, int count)
{
    printf("\n=========================================================================================\n");
    printf("%-15s | %-12s | %-16s | %-15s | %-15s\n",
           "Algorithm", "Peak Win", "Post-Drop Win", "Recovery Spd", "Avg Throughput");
    printf("-----------------------------------------------------------------------------------------\n");

    for (int i = 0; i < count; i++)
    {
        printf("%-15s | %-12.2f | %-16.2f | +%.2f/RTT    | %.2f pkts/s\n",
               results[i].name,
               results[i].peak_window,
               results[i].post_drop_window,
               results[i].recovery_speed,
               results[i].avg_throughput);
    }
    printf("=========================================================================================\n\n");
}
// === REFACTORED ORIGINAL FUNCTIONS ===

void run_automated_benchmark_algo(int sockfd, struct sockaddr_in servaddr, int algo)
{
    const char *algo_names[] = {"Basic (AIMD)", "TCP Tahoe", "TCP Reno", "TCP Vegas", "TCP Cubic", "Custom"};

    printf("\n=== Starting Automated Benchmark ===\n");

    // Execute single algorithm
    TestResult result = execute_single_algo_benchmark(sockfd, servaddr, algo, algo_names[algo - 1]);

    // Print the table with 1 row
    print_benchmark_table(&result, 1);
}

void run_automated_benchmark(int sockfd, struct sockaddr_in servaddr)
{
    TestResult results[6];
    const char *algo_names[] = {"Basic (AIMD)", "TCP Tahoe", "TCP Reno", "TCP Vegas", "TCP Cubic", "Custom"};

    printf("\n=== Starting Automated Benchmark ===\n");

    // Execute all 5 algorithms
    for (int algo = 1; algo <= 7; algo++)
    {
        results[algo - 1] = execute_single_algo_benchmark(sockfd, servaddr, algo, algo_names[algo - 1]);
    }

    // Print the table with 5 rows
    print_benchmark_table(results, 6);
}

int main()
{
    int sockfd;
    struct sockaddr_in servaddr;
    char buffer[1024];
    const char *data_packet = "DATA_PACKET";

    char server_ip[256];
    int algo_choice;

    // --- User Interface ---
    printf("=== TCP Congestion Control Simulator ===\n");

    // Prompt for IP
    printf("Enter Server IP (or type 'localhost'): ");
    if (scanf("%255s", server_ip) != 1)
    {
        printf("Error reading IP.\n");
        exit(EXIT_FAILURE);
    }

    if (strcmp(server_ip, "localhost") == 0)
    {
        strcpy(server_ip, "127.0.0.1");
    }

    // Prompt for Algorithm
    printf("\nSelect Congestion Control Algorithm:\n");
    printf("1. Standard AIMD\n");
    printf("2. Tahoe\n");
    printf("3. Reno\n");
    printf("4. Vegas\n");
    printf("5. Cubic\n");
    printf("6. Custom\n");
    printf("7. RUN AUTOMATED BENCHMARK (All Models)\n"); // NEW OPTION
    printf("Enter choice (1-7): ");

    if (scanf("%d", &algo_choice) != 1)
    {
        printf("Error reading choice.\n");
        exit(EXIT_FAILURE);
    }
    if (algo_choice < 1 || algo_choice > 7)
    {
        printf("Invalid choice. \n");
        exit(EXIT_FAILURE);
    }
    printf("========================================\n\n");

    // Create socket file descriptor
    if ((sockfd = socket(AF_INET, SOCK_DGRAM, 0)) < 0)
    {
        perror("socket creation failed");
        exit(EXIT_FAILURE);
    }

    // Set receive timeout to 0.5 seconds
    struct timeval tv;
    tv.tv_sec = 0;
    tv.tv_usec = 500000; // 500,000 microseconds = 0.5s
    if (setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) < 0)
    {
        perror("Error setting timeout");
        exit(EXIT_FAILURE);
    }

    memset(&servaddr, 0, sizeof(servaddr));
    servaddr.sin_family = AF_INET;
    servaddr.sin_port = htons(SERVER_PORT);
    servaddr.sin_addr.s_addr = inet_addr(server_ip);

    printf("Starting Lab Session on %s:%d...\n", server_ip, SERVER_PORT);
    time_last_loss = get_time(); // Initialize time

    if (algo_choice == 7)
    {
        run_automated_benchmark(sockfd, servaddr);
        close(sockfd);
        exit(0); // Exit after benchmark finishes
    }
    else if (algo_choice >= 1 && algo_choice <= 6)
    {
        run_automated_benchmark_algo(sockfd, servaddr, algo_choice);
        close(sockfd);
        exit(0); // Exit after benchmark finishes
    }

    close(sockfd);
    return 0;
}