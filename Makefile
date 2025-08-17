TARGET = xmodem_send

SRC = xmodem_send.c

HEADERS = xmodem_send.h

LIBS = -lpthread

CC = gcc

CFLAGS = -Wall

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(SRC) -o $(TARGET) $(LIBS)

clean:
	rm -f $(TARGET)
