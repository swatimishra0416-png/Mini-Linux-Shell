CC = gcc
CFLAGS = -Wall -Wextra -std=c11

all: mini-shell

mini-shell: shell.c
	$(CC) $(CFLAGS) shell.c -o mini-shell

clean:
	rm -f mini-shell