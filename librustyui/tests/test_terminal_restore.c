/* SPDX-License-Identifier: MIT
 * Verify that the curses renderer preserves the caller's shell termios,
 * including an emergency restore after a later raw-mode clobber.
 */
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <pty.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include "../tui/render.h"

static int verify(struct termios *baseline) {
   struct termios current;
   if (tcgetattr(STDIN_FILENO,&current)!=0) return 10;
   return ((current.c_lflag ^ baseline->c_lflag) &
      (ECHO|ICANON|ISIG|IEXTEN)) ? 11 : 0;
}

int main(void) {
   int master=-1,slave=-1;
   struct termios baseline={0};
   if (openpty(&master,&slave,NULL,NULL,NULL)!=0) {
      perror("openpty");
      return 1;
   }
   if (tcgetattr(slave,&baseline)!=0) return 2;
   baseline.c_lflag |= (ECHO|ICANON|ISIG);
   if (tcsetattr(slave,TCSANOW,&baseline)!=0) return 3;
   pid_t pid=fork();
   if (pid<0) return 4;
   if (pid==0) {
      close(master);
      if (setsid()<0) _exit(20);
      if (ioctl(slave,TIOCSCTTY,0)<0) _exit(21);
      if (dup2(slave,STDIN_FILENO)<0 || dup2(slave,STDOUT_FILENO)<0) _exit(22);
      if (slave>STDOUT_FILENO) close(slave);
      setenv("TERM","xterm",1);
      if (!rrui_render_init()) _exit(23);
      struct termios raw;
      if (tcgetattr(STDIN_FILENO,&raw)!=0) _exit(24);
      raw.c_lflag &= ~(ECHO|ICANON|ISIG);
      if (tcsetattr(STDIN_FILENO,TCSANOW,&raw)!=0) _exit(25);
      rrui_render_fini();
      int result=verify(&baseline);
      if (result) _exit(result);
      if (tcgetattr(STDIN_FILENO,&raw)!=0) _exit(26);
      raw.c_lflag &= ~ECHO;
      if (tcsetattr(STDIN_FILENO,TCSANOW,&raw)!=0) _exit(27);
      rrui_render_restore_shell();
      _exit(verify(&baseline));
   }
   close(slave);
   int status=0;
   if (waitpid(pid,&status,0)<0) return 5;
   close(master);
   if (!WIFEXITED(status) || WEXITSTATUS(status)!=0) {
      fprintf(stderr,"PTY termios restore failed: status=%d\n",status);
      return 6;
   }
   puts("PASS: curses termios restored and emergency echo fallback");
   return 0;
}
