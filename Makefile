CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -O2
TARGET = taller.exe

.PHONY: all clean

all: $(TARGET)

$(TARGET): main.c
	$(CC) $(CFLAGS) -o $(TARGET) main.c

clean:
	-@del $(TARGET) 2>nul || -@rm -f $(TARGET)
