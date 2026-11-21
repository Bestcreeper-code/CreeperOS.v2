#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <dirent.h>

#define LINE_MAX_LEN 256
#define MAX_ARGS 128

static bool path_is_dir(const char* dirpath, const char* name) {
    char full[LINE_MAX_LEN + 300];
    snprintf(full, sizeof(full), "%s%s", dirpath, name);
    struct stat st;
    return stat(full, &st) == 0 && S_ISDIR(st.st_mode);
}

static void complete_path(char* buf, size_t* pos, size_t start, size_t size) {
    const char* word = buf + start;
    size_t wlen = *pos - start;

    size_t slash = wlen;
    while (slash > 0 && word[slash - 1] != '/') slash--;

    char dirpath[LINE_MAX_LEN + 3];
    if (slash == 0) strcpy(dirpath, "./");
    else { memcpy(dirpath, word, slash); dirpath[slash] = '\0'; }

    const char* prefix = word + slash;
    size_t plen = wlen - slash;

    DIR* dir = opendir(dirpath);
    if (!dir) return;

    char common[256];
    int count = 0;
    bool single_is_dir = false;
    struct dirent* e;
    while ((e = readdir(dir)) != NULL) {
        const char* name = e->d_name;
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        if (name[0] == '.' && !(plen > 0 && prefix[0] == '.')) continue;
        if (strncmp(name, prefix, plen) != 0) continue;

        if (count == 0) {
            strcpy(common, name);
            single_is_dir = path_is_dir(dirpath, name);
        } else {
            size_t i = 0;
            while (common[i] && common[i] == name[i]) i++;
            common[i] = '\0';
        }
        count++;
    }
    closedir(dir);

    if (count == 0) return;

    size_t add = strlen(common) - plen;
    size_t extra = (count == 1) ? 1 : 0;   /* trailing '/' or ' ' */
    if (*pos + add + extra + 1 >= size) return;

    if (add == 0 && extra == 0) {          /* ambiguous, nothing to add */
        write(STDOUT_FILENO, "\a", 1);
        return;
    }

    memcpy(buf + *pos, common + plen, add);
    if (extra) buf[*pos + add] = single_is_dir ? '/' : ' ';
    write(STDOUT_FILENO, buf + *pos, add + extra);
    *pos += add + extra;
}

/* Write everything to fd; returns false on error (never uses stdio buffers). */
static bool write_all(int fd, const char* data, size_t len) {
    while (len > 0) {
        ssize_t n = write(fd, data, len);
        if (n <= 0) {
            perror("write");
            return false;
        }
        data += n;
        len -= (size_t)n;
    }
    return true;
}

/* Open the >> target. Regular files are appended to; devices (e.g. /dev/fb)
   are just written from their start. Returns fd or -1. */
static int open_redirect(const char* path) {
    int fd = open(path, O_WRONLY | O_CREAT, 0644);
    if (fd < 0) {
        perror("open");
        return -1;
    }
    struct stat st;
    if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode))
        lseek(fd, 0, SEEK_END);
    return fd;
}

int list_dir(int out, int argc, char* argv[]) {
    const char* path = ".";
    if (argc > 1) {
        path = argv[1];
    }

    DIR* dir = opendir(path);
    if (!dir) {
        perror("opendir");
        return 1;
    }

    bool color = (out == STDOUT_FILENO);
    struct dirent* entry;
    char line[512];
    while ((entry = readdir(dir)) != NULL) {
        int n;
        if (entry->d_type == DT_DIR) {
            if (color) n = snprintf(line, sizeof(line), "\033[93m%s/\033[0m\n", entry->d_name);
            else       n = snprintf(line, sizeof(line), "%s/\n", entry->d_name);
        } else {
            n = snprintf(line, sizeof(line), "%s\n", entry->d_name);
        }
        if (n > (int)sizeof(line) - 1) n = (int)sizeof(line) - 1;
        if (!write_all(out, line, (size_t)n)) break;
    }

    closedir(dir);
    return 0;
}

int cat_file(int out, int argc, char* argv[]) {
    if (argc < 2) {
        fprintf(stderr, "usage: cat <file>\n");
        return 1;
    }

    int in = open(argv[1], O_RDONLY);
    if (in < 0) {
        perror("open");
        return 1;
    }

    char buffer[1024];
    ssize_t n;
    while ((n = read(in, buffer, sizeof(buffer))) > 0) {
        if (!write_all(out, buffer, (size_t)n)) break;
    }

    close(in);
    return 0;
}

static int read_line(char* buf, size_t size) {
    size_t pos = 0;

    while (pos < size - 1) {
        char c;

        if (read(STDIN_FILENO, &c, 1) <= 0) {
            if (pos == 0)
                return -1;
            break;
        }

        if (c == '\n' || c == '\r') {
            write(STDOUT_FILENO, "\n", 1);
            break;
        }

        if (c == '\b' || c == 127) {
            if (pos > 0) {
                pos--;
                write(STDOUT_FILENO, "\b \b", 3);
            }
            continue;
        }

        if (c == '\t') {
            size_t start = pos;
            while (start > 0 && buf[start - 1] != ' ') start--;
            complete_path(buf, &pos, start, size);
            continue;
        }

        buf[pos++] = c;
        write(STDOUT_FILENO, &c, 1);
    }

    buf[pos] = '\0';
    return (int)pos;
}

int main(int argc, char* argv[], char* envp[])
{
    setvbuf(stdout, NULL, _IONBF, 0);

    printf("welcome to CreeperOS :^)\n");

    char buffer[LINE_MAX_LEN];
    char* new_argv[MAX_ARGS];
    int new_argc = 0;

    bool first_cmd = true;

    while (true) {
        const char* redir_path = NULL;   /* target of >>, if any */

        if (first_cmd && argc > 1) {
            new_argc = 0;
            for (int i = 1; i < argc && new_argc < MAX_ARGS - 1; i++) {
                new_argv[new_argc++] = argv[i];
            }
            new_argv[new_argc] = NULL;
            first_cmd = false;
        } else {
            first_cmd = false;

            write(STDOUT_FILENO, "> ", 2);
            new_argc = 0;
            buffer[0] = '\0';
            int len = read_line(buffer, sizeof(buffer));
            if (len < 0) {
                write(STDOUT_FILENO, "\n", 1);
                exit(0);
            }
            if (len == 0)
                continue;

            new_argc = 0;
            char* token = strtok(buffer, " \t");
            while (token != NULL && new_argc < MAX_ARGS - 1) {
                new_argv[new_argc++] = token;
                token = strtok(NULL, " \t");
            }
            new_argv[new_argc] = NULL;

            if (new_argc == 0)
                continue;
        }

        /* Parse ">> file" and strip it from argv. The shell's own stdout
           is never modified. */
        for (int i = 0; i < new_argc; i++) {
            if (strcmp(new_argv[i], ">>") != 0)
                continue;

            if (i + 1 >= new_argc) {
                fprintf(stderr, "syntax error: missing file after >>\n");
                new_argc = 0;
                break;
            }

            redir_path = new_argv[i + 1];
            for (int j = i; j + 2 <= new_argc; j++)
                new_argv[j] = new_argv[j + 2];
            new_argc -= 2;
            break;
        }
        if (new_argc == 0)
            continue;

        /* Output fd for builtins (shell's own fd 1 is never modified) */
        int out = STDOUT_FILENO;
        if (redir_path) {
            out = open_redirect(redir_path);
            if (out < 0)
                continue;
        }

        /* Builtins */
        if (strcmp(new_argv[0], "cd") == 0) {
            if (new_argc < 2) {
                fprintf(stderr, "cd: missing argument\n");
            } else if (chdir(new_argv[1]) < 0) {
                perror("chdir");
            }
        }
        else if (strcmp(new_argv[0], "ls") == 0) {
            list_dir(out, new_argc, new_argv);
        }
        else if (strcmp(new_argv[0], "cat") == 0) {
            cat_file(out, new_argc, new_argv);
        }
        else if (strcmp(new_argv[0], "clear") == 0) {
            write(STDOUT_FILENO, "\033[H\033[J", 6);
        }
        else if (strcmp(new_argv[0], "exit") == 0) {
            if (out != STDOUT_FILENO) close(out);
            exit(new_argc > 1 ? atoi(new_argv[1]) : 0);
        }
        else {
            /* External program: redirect only inside the child */
            pid_t pid = fork();

            if (pid == 0) {
                if (redir_path) {
                    int fd = open_redirect(redir_path);
                    if (fd < 0)
                        _exit(1);
                    dup2(fd, STDOUT_FILENO);
                    close(fd);
                }
                execve(new_argv[0], new_argv, envp);
                perror("exec");
                _exit(1);
            } else if (pid > 0) {
                waitpid(pid, NULL, 0);
            } else {
                perror("fork");
            }
        }

        if (out != STDOUT_FILENO)
            close(out);
    }

    return 0;
}