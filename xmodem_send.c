
#include </home/nima/Nima/mahateronic/vpnmodem/xmodemsender/xmodem_send.h>

int             uart_fd;
pthread_mutex_t tx_mutex = PTHREAD_MUTEX_INITIALIZER;
unsigned char   rx_buffer[RX_BUFFER_SIZE] = {0};
char            tx_buffer[TX_BUFFER_SIZE] = {0};
int             tx_len = 0;
int             rx_len = 0;
pthread_mutex_t control_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t  control_cond = PTHREAD_COND_INITIALIZER;
bool            threads_paused = false; 
bool            is_rx_thread_pause = NO;
bool            is_tx_thread_pause = NO;


void print_state(const char *input_string) {
    static char prev[1024] = "";  // saving last string

    if (strcmp(input_string, prev) != 0) {
        printf("\n------------------------------------\n");
        printf("%s", input_string);
        strncpy(prev, input_string, sizeof(prev) - 1);
        prev[sizeof(prev) - 1] = '\0';  // ensuring from end of the string
    }
}

speed_t int_to_speed_t(int baudrate) {
    switch (baudrate) {
        case 0: return B0;
        case 50: return B50;
        case 75: return B75;
        case 110: return B110;
        case 134: return B134;
        case 150: return B150;
        case 200: return B200;
        case 300: return B300;
        case 600: return B600;
        case 1200: return B1200;
        case 1800: return B1800;
        case 2400: return B2400;
        case 4800: return B4800;
        case 9600: return B9600;
        case 19200: return B19200;
        case 38400: return B38400;
        case 57600: return B57600;
        case 115200: return B115200;
        case 230400: return B230400;
        default:
            return (speed_t)-1;
    }
}

int uart_init(const char *device, uint8_t non_blk_md) {
    
    int fd = 0;
    // open(MAIN_UART_PATH, O_RDWR | O_NOCTTY | O_NONBLOCK);

    if(non_blk_md) fd = open(device, O_RDWR | O_NOCTTY | O_NONBLOCK);
    else fd = open(device, O_RDWR | O_NOCTTY);

    if (fd < 0) {
        perror("open UART");
        return -1;
    }

    struct termios options;
    tcgetattr(fd, &options);

    cfsetispeed(&options, int_to_speed_t(BAUDRATE));
    cfsetospeed(&options, int_to_speed_t(BAUDRATE));

    options.c_cflag |= (CLOCAL | CREAD);   // فعال کردن دریافت
    options.c_cflag &= ~CSIZE;
    options.c_cflag |= CS8;                // 8 بیت دیتا
    options.c_cflag &= ~PARENB;            // بدون Parity
    options.c_cflag &= ~CSTOPB;            // یک بیت توقف
    // options.c_cflag &= ~CRTSCTS;           // بدون کنترل جریان

    options.c_lflag &= ~(ICANON | ECHO | ECHOE | ISIG); // raw input
    options.c_iflag &= ~(IXON | IXOFF | IXANY);         // بدون کنترل نرم‌افزاری
    options.c_oflag &= ~OPOST;                          // raw output

    if(non_blk_md)
    {
        options.c_cc[VMIN] = 1;     						// minimum character = 0
        // options.c_cc[VTIME] = (int)(RX_BUFFER_SIZE*10/BAUDRATE)*10;  // timeout = c_cc[VTIME]*100ms
        options.c_cc[VTIME] = 10;  // timeout = c_cc[VTIME]*100ms
    }

    tcsetattr(fd, TCSANOW, &options);
    return fd;
}


void *receiver_thread(void *arg) {
    UART_RCV_MODE uart_rcv_mode = RECEIVE_READY;
    unsigned char rx_buffer_tmp[RX_BUFFER_SIZE] = {0};
    unsigned char rx_accumulated_buffer[1024] = {0}; // بافر تجمیع
    int rx_len_tmp = 0;
    size_t accumulated_len = 0;

    fd_set read_fds;
    struct timeval timeout;
    struct timeval last_recv_time, current_time;

    int data_waiting = 0;

    uint32_t rcv_timeout = (RX_BUFFER_SIZE*10/BAUDRATE) /*sec*/ *1000000 /*usec*/;

    // زمان شروع اولیه رو تنظیم کن
    gettimeofday(&last_recv_time, NULL);

    while (1) {

        pthread_mutex_lock(&control_mutex);
        while (threads_paused) {
            is_rx_thread_pause = YES;
            pthread_cond_wait(&control_cond, &control_mutex);
        }
        pthread_mutex_unlock(&control_mutex);
        is_rx_thread_pause = NO;

        FD_ZERO(&read_fds);
        FD_SET(uart_fd, &read_fds);

        timeout.tv_sec = 0;
        timeout.tv_usec = 10000; // 10ms

        int sel = select(uart_fd + 1, &read_fds, NULL, NULL, &timeout);

        if (sel > 0 && FD_ISSET(uart_fd, &read_fds)) {
            rx_len_tmp = read(uart_fd, rx_buffer_tmp, sizeof(rx_buffer_tmp));
            if (rx_len_tmp > 0) {
                // تجمیع در بافر
                if (accumulated_len + rx_len_tmp < sizeof(rx_accumulated_buffer)) {
                    memcpy(rx_accumulated_buffer + accumulated_len, rx_buffer_tmp, rx_len_tmp);
                    accumulated_len += rx_len_tmp;
                    gettimeofday(&last_recv_time, NULL); // بروزرسانی زمان دریافت
                    data_waiting = 1;
                } else {
                    fprintf(stderr, "ERROR: BUFFER IS FULL!\r\n");
                    accumulated_len = 0; // بافر را خالی کن
                }

                memset(rx_buffer_tmp, 0, sizeof(rx_buffer_tmp));
                rx_len_tmp = 0;
            } else if (rx_len_tmp < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                perror("FAIL IN READING UART PORT\r\n");
                break;
            }
        }

        // اگر rcv_timeout ثانیه از آخرین دریافت گذشته و داده‌ای منتظر پردازش داریم
        gettimeofday(&current_time, NULL);
        long diff_usec = (current_time.tv_sec - last_recv_time.tv_sec) * 1000000L +
                         (current_time.tv_usec - last_recv_time.tv_usec);

        if (data_waiting && diff_usec >= rcv_timeout) { 

            memset(rx_buffer, 0, sizeof(rx_buffer));
            memcpy(rx_buffer, rx_accumulated_buffer, accumulated_len);
            rx_len = accumulated_len;
            // printf("FRAME (%d bytes): ", rx_len);
            // for (size_t i = 0; i < rx_len; i++) {
            //     printf("%02X ", rx_buffer[i]);
            // }
            // printf("\r\n");

            // پاکسازی
            accumulated_len = 0;
            memset(rx_accumulated_buffer, 0, sizeof(rx_accumulated_buffer));
            data_waiting = 0;
        }
    }

    return NULL;
}

void *sender_thread(void *arg) {

    printf("--->sender_thread\r\n");
    while (1) {

        pthread_mutex_lock(&control_mutex);
        while (threads_paused) {
            is_tx_thread_pause = YES;
            pthread_cond_wait(&control_cond, &control_mutex);
        }
        pthread_mutex_unlock(&control_mutex);
        is_tx_thread_pause = NO;

        // pthread_mutex_lock(&tx_mutex);
        if (tx_len > 0) {
            int written = write(uart_fd, tx_buffer, tx_len);
            if (written > 0) {
                printf("SENT: %d B\n", written);
                memset(tx_buffer, 0, sizeof(tx_buffer));
                tx_len = 0;
            }
        }
        // pthread_mutex_unlock(&tx_mutex);
        usleep(10000);  // 10ms
    }
    return NULL;
}

// void queue_send(const char *data) {
//     pthread_mutex_lock(&tx_mutex);
//     strncpy(tx_buffer, data, TX_BUFFER_SIZE);
//     tx_len = strlen(tx_buffer);
//     pthread_mutex_unlock(&tx_mutex);
// }

unsigned char calculate_checksum(unsigned char* data, int size) {
    unsigned char sum = 0;
    for (int i = 0; i < size; ++i)
        sum += data[i];
    return sum;
}

/* // sendfile
// void send_file(FILE* file) {
//     unsigned char block[BLOCK_SIZE];
//     unsigned char packet[BLOCK_SIZE + 4]; // SOH + blk num + ~blk num + data + checksum
//     int block_num = 1;

//     printf("XMDM => Waiting for NAK to start...\n");

//     // منتظر دریافت NAK از طرف گیرنده
//     while (1) {
//         if (rx_len > 0) {
//             if (rx_buffer[0] == NAK) {
//                 printf("XMDM => Received NAK. Starting transmission...\n");
//                 rx_len = 0;
//                 memset(rx_buffer, 0, sizeof(rx_buffer));
//                 break;
//             } else {
//                 printf("XMDM => Unexpected response before start: %02X\n", rx_buffer[0]);
//                 rx_len = 0;
//                 memset(rx_buffer, 0, sizeof(rx_buffer));
//             }
//         }
//         usleep(10000); // 10ms
//     }

//     while (!feof(file)) {
//         int bytes_read = fread(block, 1, BLOCK_SIZE, file);
//         if (bytes_read < BLOCK_SIZE) {
//             memset(block + bytes_read, 0x1A, BLOCK_SIZE - bytes_read); // پر کردن با Ctrl+Z
//         }

//         packet[0] = SOH;
//         packet[1] = block_num;
//         packet[2] = 255 - block_num;
//         memcpy(&packet[3], block, BLOCK_SIZE);
//         packet[BLOCK_SIZE + 3] = calculate_checksum(block, BLOCK_SIZE);

//         // ارسال packet از طریق sender_thread
//         pthread_mutex_lock(&tx_mutex);
//         memcpy(tx_buffer, packet, BLOCK_SIZE + 4);
//         tx_len = BLOCK_SIZE + 4;
//         pthread_mutex_unlock(&tx_mutex);

//         // منتظر دریافت ACK یا NAK
//         int wait_time = 0;
//         while (wait_time < 3000) { // حداکثر 3 ثانیه صبر کن
//             if (rx_len > 0) {
//                 unsigned char response = rx_buffer[0];
//                 rx_len = 0;
//                 memset(rx_buffer, 0, sizeof(rx_buffer));

//                 if (response == ACK) {
//                     printf("Block %d sent successfully.\n", block_num);
//                     block_num++;
//                     break;
//                 } else if (response == NAK) {
//                     printf("NAK received. Resending block %d...\n", block_num);
//                     break;
//                 } else {
//                     printf("Unexpected response: 0x%02X\n", response);
//                 }
//             }
//             usleep(10000); // 10ms
//             wait_time += 10;
//         }
//     }

//     // ارسال پایان انتقال
//     pthread_mutex_lock(&tx_mutex);
//     tx_buffer[0] = EOT;
//     tx_len = 1;
//     pthread_mutex_unlock(&tx_mutex);

//     // منتظر دریافت ACK
//     int wait_time = 0;
//     while (wait_time < 3000) {
//         if (rx_len > 0) {
//             unsigned char response = rx_buffer[0];
//             rx_len = 0;
//             memset(rx_buffer, 0, sizeof(rx_buffer));

//             if (response == ACK) {
//                 printf("Success Transmission.\n");
//             } else {
//                 printf("Fail in end of transmission: 0x%02X\n", response);
//             }
//             break;
//         }
//         usleep(10000); // 10ms
//         wait_time += 10;
//     }

// }
*/


void send_file(int serial_fd, FILE* file) {
    unsigned char block[BLOCK_SIZE];
    unsigned char packet[BLOCK_SIZE + 4]; // SOH + blk num + ~blk num + data + checksum
    int block_num = 1;

    // Waiting for receiving NAK
    printf("XMDM=>Waiting for NAK to start ...\n");
    unsigned char response;
    do {
        read(serial_fd, &response, 1);
    } while (response != NAK);
    write(serial_fd, (unsigned char[]){NAK}, 1);

    printf("XMDM=>Starting sending ...\n");

    while (!feof(file)) {
        int bytes_read = fread(block, 1, BLOCK_SIZE, file);
        if (bytes_read < BLOCK_SIZE) {
            memset(block + bytes_read, 0x1A, BLOCK_SIZE - bytes_read); // Filling with Ctrl+Z
        }

        packet[0] = SOH;
        packet[1] = block_num;
        packet[2] = 255 - block_num;
        memcpy(&packet[3], block, BLOCK_SIZE);
        packet[BLOCK_SIZE + 3] = calculate_checksum(block, BLOCK_SIZE);

        do
        {
            int ret = write(serial_fd, packet, BLOCK_SIZE + 4);
            printf("ret write :%d\r\n", ret);
            usleep(10);
            ret = read(serial_fd, &response, 1);
            printf("ret read :%d\r\n", ret);

            if (response == ACK) {
                printf("Block %d is sent.\n", block_num);
                block_num++;
            } else {
                printf("Fail in sending block %d. Resending...\n", block_num);
            }
        } while (response != ACK);
    }

    // End Of Transmission
    write(serial_fd, (unsigned char[]){EOT}, 1);
    read(serial_fd, &response, 1);
    if (response == ACK) {
        printf("Success Transmission.\n");
    } else {
        printf("Fail in end of transmission.\n");
    }
}

// void *xmodem_send_thread(void *arg) {
//     FILE* file = fopen(FILE_PATH, "rb");
//     if (!file) {
//         perror("Error in opening file");
//     } else {
//         pause_rx_tx_threads();
//         send_file(uart_fd, file);
//         resume_rx_tx_threads();
//         fclose(file);
//     }
//     return NULL;
// }

uint16_t crc16_modbus(const uint8_t *data, uint16_t len) {
    uint16_t crc = 0xFFFF;  // Initial CRC
    for (uint16_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint8_t j = 0; j < 8; j++) {
            if (crc & 0x0001)
                crc = (crc >> 1) ^ 0xA001;
            else
                crc >>= 1;
        }
    }
    return crc;
}

void send_req_frame (TYPE_FIELD cmd, char* payload)
{
    size_t header_len = 4;
	size_t crc_len = 2;
	size_t payload_len = strlen(payload);
	size_t size_of_req = header_len + payload_len + crc_len + 1;

	unsigned char req_frame[size_of_req];
	memset(req_frame, 0, size_of_req);

    req_frame[0] = START_FLAG;
    req_frame[1] = (unsigned char) (((strlen(payload)) & 0xFF00) >> 8);
    req_frame[2] = (unsigned char) ((strlen(payload)) & 0x00FF);
    req_frame[3] = TF_CMD;

    memcpy(&req_frame[4], payload, strlen(payload));

    uint16_t crc16 = crc16_modbus((const uint8_t *) req_frame, 4 + strlen(payload));

    req_frame[4 + strlen(payload)] = (unsigned char) ((crc16 & 0xFF00) >> 8);
    req_frame[5 + strlen(payload)] = (unsigned char) ((crc16 & 0x00FF));

    req_frame[6 + strlen(payload)] = END_FLAG;
    
    printf("SND CMD: \"\n%s\n\"\n", payload);
    // for (int i=0; i<(7 + strlen(payload)); i++)
    // {
    //     printf("%.2X-", req_frame[i]);
    // }
    // printf("\r\n");

    memcpy(tx_buffer, req_frame, 7 + strlen(payload));
    tx_len = 7 + strlen(payload);
}

int check_res_frame(unsigned char* res_frame, size_t frame_len, char* payload_out, size_t* payload_len_out)
{
	// printf("FRAME(%ld): ", frame_len);
	// for(int i=0; i<frame_len; i++)
	// {
	// 	printf("0x%.2X-", res_frame[i]);
	// }
	// printf("\r\n");

	*payload_len_out = 0;

	if (frame_len < 7) 							return -1;
	if (res_frame[0] != START_FLAG)				return -2;
	if (res_frame[frame_len - 1] != END_FLAG) 	return -3;

	size_t header_len = 4;
	size_t crc_len = 2;
	size_t payload_len = frame_len - (header_len + crc_len + 1);

	if (payload_len != ((((uint16_t)(res_frame[1])) << 8) & 0xFF00)+((uint16_t)(res_frame[2]))) return -4;

	uint16_t crc16 = crc16_modbus ((const uint8_t *)res_frame, header_len+payload_len);

	// printf("CRC (len:%ld-c0x%X) H:(0x%X) L:(0x%X)\r\n",
			// header_len+payload_len, crc16, ((uint8_t)((crc16 & 0xFF00) >> 8)), ((uint8_t)((crc16 & 0x00FF))));

	if (res_frame[frame_len-3] != ((uint8_t)((crc16 & 0xFF00) >> 8))) 	return -5; //CRC High
	if (res_frame[frame_len-2] != ((uint8_t)(crc16 & 0x00FF))) 			return -6; //CRC LOW

    memcpy(payload_out, &res_frame[header_len], payload_len);
    payload_out[payload_len] = '\0'; // Just if the context is ASCII

    *payload_len_out = payload_len;

    printf("RCV RES= \"\n%s\n\"", payload_out);

	return 0;
}

void pause_rx_tx_threads() {
    pthread_mutex_lock(&control_mutex);
    threads_paused = true;
    pthread_mutex_unlock(&control_mutex);
}

void resume_rx_tx_threads() {
    pthread_mutex_lock(&control_mutex);
    threads_paused = false;
    pthread_cond_broadcast(&control_cond);  // همه‌ی threadها را بیدار کن
    pthread_mutex_unlock(&control_mutex);
}

int main() {

    uint8_t timeout;
    STATES state = SEND_START_REQUEST;

    char payload_out[RX_BUFFER_SIZE] = {0};
    unsigned char res_buffer[RX_BUFFER_SIZE] = {0};
    int res_size;
    size_t payload_len_out;
    char input[1024];

    uart_fd = uart_init(UART_DEVICE, YES);
    if (uart_fd < 0) {
        return 1;
    }

    pthread_t rx_thread, tx_thread, xmodem_thread;
    pthread_create(&rx_thread, NULL, receiver_thread, NULL);
    pthread_create(&tx_thread, NULL, sender_thread, NULL);
   
    printf("###@ CONFIG TRNASMISSION @###\r\n");

    while(1)
    {
        switch (state)
        {
            case SEND_START_REQUEST:
                print_state("STATE: SEND_START_REQUEST\r\n");
                send_req_frame(TF_CMD, "START-REQ");
                state = WAIT_FOR_START_REQUEST_RES;
            break;

            case WAIT_FOR_START_REQUEST_RES:
                print_state("STATE: WAIT_FOR_START_REQUEST_RES\r\n");
                if(rx_len > 0)
                {
                    timeout = 0;

                    memset(res_buffer, 0, sizeof(res_buffer));
                    memset(payload_out, 0, sizeof(payload_out));

                    memcpy(res_buffer, rx_buffer, rx_len);
                    res_size = rx_len;

                    memset(rx_buffer, 0, sizeof(rx_buffer));
                    rx_len = 0;
                    
                    int ret = check_res_frame(res_buffer, res_size, payload_out, &payload_len_out);
                    if(!ret)
                    {
                        // printf("RES(%zu B): %s\r\n", payload_len_out, payload_out);
                        state = WAIT_FOR_ENTER_REQUEST;
                    }
                    else
                    {
                        printf("ERROR IN RES (RET=%d)\r\n", ret);
                        state = SEND_START_REQUEST;
                    }
                }
                else
                {
                    timeout ++;
                    if (timeout>TIMEOUT) 
                    {
                        timeout = 0;
                        state = SEND_START_REQUEST;
                    }
                }

            break;

            case WAIT_FOR_ENTER_REQUEST:
                print_state("#STATE: WAIT_FOR_ENTER_REQUEST\r\n");
                memset(input, 0, sizeof(input));
                printf("Enter COMMAND: ");
                // fgets(input, sizeof(input), stdin);
                strncpy(input, "SET-FILE", 8);
                if (!strncmp(input, "STOP-REQ", 8))  
                {
                    send_req_frame(TF_CMD, input);
                    state = WAIT_FOR_RELEASE_RES;
                }
                if (!strncmp(input, "SET-FILE", 8))  
                {
                    state = SEND_START_TRANS_FILE_REQUEST;
                }
                else 
                {
                    send_req_frame(TF_CMD, input);
                    state = WAIT_FOR_MAIN_REQUEST_RES;
                }
            break;

            case SEND_MAIN_REQUEST:
                print_state("#STATE: SEND_MAIN_REQUEST\r\n");
                send_req_frame(TF_CMD, input);
                state = WAIT_FOR_MAIN_REQUEST_RES;
            break;

            case WAIT_FOR_MAIN_REQUEST_RES:
                print_state("#STATE: WAIT_FOR_MAIN_REQUEST_RES\r\n");
                if(rx_len > 0)
                {
                    timeout = 0;

                    memset(res_buffer, 0, sizeof(res_buffer));
                    memset(payload_out, 0, sizeof(payload_out));

                    memcpy(res_buffer, rx_buffer, rx_len);
                    res_size = rx_len;

                    memset(rx_buffer, 0, sizeof(rx_buffer));
                    rx_len = 0;
                    
                    int ret = check_res_frame(res_buffer, res_size, payload_out, &payload_len_out);
                    if(!ret)
                    {
                        // printf("RES(%zu B): %s\r\n", payload_len_out, payload_out);
                        state = WAIT_FOR_ENTER_REQUEST;
                    }
                    else
                    {
                        printf("ERROR IN RES FRAME (RET=%d)\r\n", ret);
                        state = SEND_MAIN_REQUEST;
                    }
                }
                else
                {
                    timeout ++;
                    if (timeout>TIMEOUT) 
                    {
                        timeout = 0;
                        state = SEND_MAIN_REQUEST;
                    }
                }
            break;

            case SEND_START_TRANS_FILE_REQUEST:
                print_state("#STATE: SEND_START_TRANS_FILE_REQUEST\r\n");

                send_req_frame(TF_CMD, "SET-FILE");
                state = WAIT_FOR_START_TRANS_FILE_RES;
            break;

            case WAIT_FOR_START_TRANS_FILE_RES:
                print_state("#STATE: WAIT_FOR_START_TRANS_FILE_RES\r\n");
                if(rx_len > 0)
                {
                    timeout = 0;

                    memset(res_buffer, 0, sizeof(res_buffer));
                    memset(payload_out, 0, sizeof(payload_out));

                    memcpy(res_buffer, rx_buffer, rx_len);
                    res_size = rx_len;

                    memset(rx_buffer, 0, sizeof(rx_buffer));
                    rx_len = 0;
                    
                    int ret = check_res_frame(res_buffer, res_size, payload_out, &payload_len_out);
                    if(!ret)
                    {
                        // printf("RES(%zu B): %s\r\n", payload_len_out, payload_out);
                        FILE* file = fopen(FILE_PATH, "rb");
                        if (!file) {
                            perror("Error in opening file");
                        } else {
                            pause_rx_tx_threads();
                            while(!is_rx_thread_pause || !is_tx_thread_pause)
                            {
                                print_state ("WAIT FOR PAUSING RX/TX THREADS ...\r\n");
                                usleep (20000);
                            }

                            close(uart_fd);
                            uart_fd = uart_init(UART_DEVICE, NO);
                            if (uart_fd >=0) printf("uart init in BLOCK MODE\r\n");

                            send_file(uart_fd, file);

                            close(uart_fd);
                            uart_fd = uart_init(UART_DEVICE, YES);
                            if (uart_fd >=0) printf("uart init in NONBLOCK MODE\r\n");

                            resume_rx_tx_threads();
                            fclose(file);
                        }
                        printf("File transmission SUCCESSFUL \r\n");
                        state = WAIT_FOR_ENTER_REQUEST;
                    }
                    else
                    {
                        printf("ERROR IN RES FRAME(len:%d) (RET=%d)\r\n", res_size, ret);
                        state = SEND_START_TRANS_FILE_REQUEST;
                    }
                }
                else
                {
                    timeout ++;
                    if (timeout>TIMEOUT) 
                    {
                        timeout = 0;
                        state = SEND_START_TRANS_FILE_REQUEST;
                    }
                }
            break;

            case SEND_RELEASE_REQUEST:
                print_state("#STATE: SEND_RELEASE_REQUEST\r\n");
                send_req_frame(TF_CMD, "STOP-REQ");
                state = WAIT_FOR_RELEASE_RES;
            break;

            case WAIT_FOR_RELEASE_RES:
                print_state("#STATE: WAIT_FOR_RELEASE_RES\r\n");
                if(rx_len > 0)
                {
                    timeout = 0;

                    memset(res_buffer, 0, sizeof(res_buffer));
                    memset(payload_out, 0, sizeof(payload_out));

                    memcpy(res_buffer, rx_buffer, rx_len);
                    res_size = rx_len;

                    memset(rx_buffer, 0, sizeof(rx_buffer));
                    rx_len = 0;
                    
                    int ret = check_res_frame(res_buffer, res_size, payload_out, &payload_len_out);
                    if(!ret)
                    {
                        // printf("RES(%zu B): %s\r\n", payload_len_out, payload_out);
                        printf("! APP CLOSED !\n");
                        exit(0);
                    }
                    else
                    {
                        printf("ERROR IN RES FRAME (RET=%d)\r\n", ret);
                        state = SEND_RELEASE_REQUEST;
                    }
                }
                else
                {
                    timeout ++;
                    if (timeout>TIMEOUT) 
                    {
                        timeout = 0;
                        state = SEND_RELEASE_REQUEST;
                    }
                }
            break;

            default:
                printf("! APP CLOSED !\n");
                exit(0);
            break;
        }

        sleep(1);
    }

    // FILE* file = fopen(FILE_PATH, "rb");
    // if (!file) {
    //     perror("Error in opening file");
    //     return 1;
    // }

    // send_file(uart_fd, file);

    // close(uart_fd);
    // fclose(file);
    return 0;
}
