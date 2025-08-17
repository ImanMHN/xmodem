/*
 * main.h
 *
 *  Created on: Jun 18, 2025
 *      Author: nima
 */

#ifndef XMODEM_SEND_H_
#define XMODEM_SEND_H_

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>
#include <time.h>
#include <pthread.h>
#include <sys/select.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/time.h>
#include <stdbool.h>

#define SOH 0x01
#define EOT 0x04
#define ACK 0x06
#define NAK 0x15
#define CAN 0x18
#define BLOCK_SIZE 128

#define UART_DEVICE     "/dev/ttyUSB1"
#define BAUDRATE        9600
#define RX_BUFFER_SIZE  1024
#define TX_BUFFER_SIZE  1024
#define FILE_PATH       "delta_config.enc"

#define START_FLAG  0x7E
#define END_FLAG    0x7E

#define TIMEOUT     3*100

#define NO          0
#define YES         1

typedef enum
{
    SEND_START_REQUEST,
    WAIT_FOR_START_REQUEST_RES,
    WAIT_FOR_ENTER_REQUEST,
    SEND_MAIN_REQUEST,
    WAIT_FOR_MAIN_REQUEST_RES,
    SEND_RELEASE_REQUEST,
    WAIT_FOR_RELEASE_RES,
    SEND_START_TRANS_FILE_REQUEST,
    WAIT_FOR_START_TRANS_FILE_RES
}STATES;

typedef enum
{
	RECEIVE_READY,
	FILL_UART_BUFFER,
	CHECK_REMAINED_DATA,
	ANALYZE_FRAME,
	CONFIG_MODE

}UART_RCV_MODE;

typedef enum
{
	TF_CMD = 0x01,
	TF_ACK = 0x02,
	TF_ERR = 0x03,
	TF_STS = 0x04
}TYPE_FIELD;


void            print_state(const char *input_string);
speed_t         int_to_speed_t(int baudrate);
int             uart_init(const char *device, uint8_t non_blk_md);
void            *receiver_thread(void *arg);
void            *sender_thread(void *arg);
// void            queue_send(const char *data);
unsigned char   calculate_checksum(unsigned char* data, int size);
void            send_xmodem_file(int serial_fd, FILE* file);
// void            *xmodem_send_thread(void *arg);
uint16_t        crc16_modbus(const uint8_t *data, uint16_t len);
void            send_xmodem_frame (TYPE_FIELD cmd, char* payload);
int             check_res_frame(unsigned char* res_frame, size_t frame_len, char* payload_out, size_t* payload_len_out);
void            pause_rx_tx_threads();
void            resume_rx_tx_threads();



#endif /* XMODEM_SEND_H_ */