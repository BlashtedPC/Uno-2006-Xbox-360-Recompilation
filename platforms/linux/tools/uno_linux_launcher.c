/* Standalone Linux setup/settings entry point. Contains no game data. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#if !defined(UNO_LAUNCH_SCRIPT)
#error UNO_LAUNCH_SCRIPT must name the packaged shell entry point
#endif

int main(int argc,char** argv) {
  size_t capacity=256;
  char* path=NULL;
  ssize_t count;
  for (;;) {
    char* memory=realloc(path,capacity);
    if (!memory) {free(path);return 1;}
    path=memory;
    count=readlink("/proc/self/exe",path,capacity-1);
    if (count<0) { perror("UNO could not find its launch program");free(path);return 1; }
    if ((size_t)count<capacity-1) break;
    if (capacity>65536) {free(path);return 1;}
    capacity*=2;
  }
  path[count]=0;
  char* slash=strrchr(path,'/');
  if (!slash) { free(path); return 1; }
  static const char script[]=UNO_LAUNCH_SCRIPT;
  size_t parent=(size_t)(slash-path)+1;
  size_t needed=parent+sizeof(script);
  if (needed>capacity) {
    char* memory=realloc(path,needed);
    if (!memory) {free(path);return 1;}
    path=memory;
  }
  memcpy(path+parent,script,sizeof(script));
  if (argc<1 || (size_t)argc>(SIZE_MAX/sizeof(char*))-2) {free(path);return 1;}
  char** command=calloc((size_t)argc+2,sizeof(char*));
  if (!command) {free(path);return 1;}
  command[0]="/bin/sh";
  command[1]=path;
  for (int i=1;i<argc;++i) command[i+1]=argv[i];
  execv(command[0],command);
  fprintf(stderr,"UNO could not start %s: %s\n",path,strerror(errno));
  free(path);free(command);return 1;
}
