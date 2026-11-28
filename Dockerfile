FROM gcc:12

WORKDIR /app

COPY shell.c .

RUN gcc -Wall -Wextra -std=c11 shell.c -o mini-shell

CMD ["./mini-shell"]
