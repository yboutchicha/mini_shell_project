#include "Evaluation.h"
#include "Shell.h"

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>
#define ERROR 2

void handle_zombies(int sig){
   //when usin -1 and WNOHANG, waitpid() wil check if any zombi/children exist
  while(waitpid(-1, NULL, WNOHANG)>0);
}

int evaluateExpr(Expression *expr) {
  static int first = 1;
  int stat;
  if (first) {
    // code d'initialisation
    first = 0;
  }
  struct sigaction sa;
  sa.sa_handler= &handle_zombies;
  sa.sa_flags= SA_RESTART;
  sigaction(SIGCHLD, &sa, NULL);
  if(expr->type==ET_SIMPLE){
    if(!(expr->left==NULL && expr->right==NULL)){
      fprintf(stderr, "A simple external command has no sub-expressions!!!\n");
      exit(1);
    }
    int pid= fork();
    
    //child process
    if(pid==0){
      setpgid(0, 0);
      execvp(expr->argv[0], expr->argv);
      perror("execv failed in ET_SIMPLE");
      shellStatus = 1;
      exit(shellStatus);
    }
    //Parent process
    else{
      int stat;
      setpgid(pid, pid);
      waitpid(pid, &stat, 0);
      if(WIFEXITED(stat)){
        shellStatus = WEXITSTATUS(stat); //command executed succesfully 
      }
      else{
        shellStatus = 1; //command did not execut succesfully 
      }
    }
    
    return shellStatus;
  }
  else if(expr->type==ET_REDIRECT){
    int old_stdin=-1, old_stdout=-1, redir_in= -1, redir_out=-1;
    //case of the redirection of the standard input
    if(expr->redirect.type==REDIR_IN || (expr->left->type==ET_REDIRECT && expr->redirect.type==REDIR_OUT &&expr->left->redirect.type==REDIR_IN)){
      //case of the multiple redirction of the standard input
      if(expr->left->type==ET_REDIRECT && expr->redirect.type==REDIR_OUT &&expr->left->redirect.type==REDIR_IN)
        redir_in=open(expr->left->redirect.fileName, O_RDONLY);
      else 
        redir_in=open(expr->redirect.fileName, O_RDONLY);
      old_stdin= dup(STDIN_FILENO);
      dup2(redir_in, STDIN_FILENO);
      
    }
    //case of the redirction of the standard output
    if(expr->redirect.type==REDIR_OUT|| expr->redirect.type==REDIR_APP ||(expr->left->type==ET_REDIRECT && expr->redirect.type==REDIR_OUT &&expr->left->redirect.type==REDIR_IN)){

      if(expr->redirect.type==REDIR_APP)//case for prolongation mode >>
        redir_out=open(expr->redirect.fileName, O_WRONLY|O_CREAT|O_APPEND, 0666);
      else
        redir_out=open(expr->redirect.fileName, O_WRONLY|O_CREAT|O_TRUNC, 0666);
      old_stdout= dup(STDOUT_FILENO);

      dup2(redir_out, STDOUT_FILENO);
      //case for simultantious exits &>
      if(expr->redirect.fd==-1 || expr->left->redirect.fd==-1){
        dup2(redir_out, STDERR_FILENO);
      }
    }
    int pid= fork();
    
    //child process
    if(pid==0){
      if(expr->left->type==ET_REDIRECT && expr->redirect.type==REDIR_OUT &&expr->left->redirect.type==REDIR_IN)
        execvp(expr->left->left->argv[0], expr->left->left->argv);
      else
        execvp(expr->left->argv[0], expr->left->argv);
      perror("execv failed in ET_SIMPLE");
      shellStatus = 1;
      exit(shellStatus);
    }
    //Parent process
    else {
      waitpid(pid, &stat, 0);
    }

    if(old_stdout!=-1 ){
      dup2(old_stdout, STDOUT_FILENO);
      close(old_stdout);
      close(redir_out);
    }
    if(old_stdin!=-1){
      dup2(old_stdin, STDIN_FILENO);
      close(redir_in);
      close(old_stdin); 
    }
    if(WIFEXITED(stat)){
        shellStatus = WEXITSTATUS(stat); //comand executed succesfully 
    }
    else{
        shellStatus = 1; //comand did not execut sucesfully 
    }    
    return shellStatus;
  }
  //case for ; && and ||
  else if(expr->type==ET_SEQUENCE || expr->type==ET_SEQUENCE_AND || expr->type==ET_SEQUENCE_OR){
    int stat;
    int pid = fork();
    if (pid == 0) {
      evaluateExpr(expr->left);
      exit(shellStatus);
    }
    waitpid(pid, &stat, 0);

    if (WIFEXITED(stat)) {
      shellStatus = WEXITSTATUS(stat);
    } else {
      shellStatus = ERROR; 
    }

    int need_right = 0;
    if (expr->type == ET_SEQUENCE) {
      need_right = 1;
    } else if (expr->type == ET_SEQUENCE_AND) {
      need_right = (shellStatus == 0);
    } else if (expr->type == ET_SEQUENCE_OR) {
      need_right = (shellStatus != 0);
    }

    if (need_right) {
      int pid2 = fork();
      if (pid2 == 0) {
        evaluateExpr(expr->right);
        exit(shellStatus);
      }
      
      waitpid(pid2, &stat, 0);

      if (WIFEXITED(stat)) {
        shellStatus = WEXITSTATUS(stat);
      } else {
        shellStatus = 1;
      }
    }

    return shellStatus;
  }
  //case for pipe(we do it in a recursive way, a simpler solution)
  else if(expr->type==ET_PIPE){
      int fd[2];
      int status;
      if(pipe(fd)==-1) return 1;

      int pid= fork();
      if(pid==0){
        close(fd[0]);
        dup2(fd[1], STDOUT_FILENO);
        close(fd[1]);

        evaluateExpr(expr->left);
        exit(shellStatus);
      }

      int pid2= fork();
      if(pid2==0){
        close(fd[1]);
        dup2(fd[0], STDIN_FILENO);
        close(fd[0]);

        evaluateExpr(expr->right);
        exit(shellStatus);
      }

      close(fd[0]);
      close(fd[1]);
      waitpid(pid, &status, 0);
      waitpid(pid2, &status, 0);
      shellStatus = 1;
      if(WIFEXITED(status)) shellStatus = WEXITSTATUS(status);
      return shellStatus;
  }
  else if(expr->type==ET_BG){
    int pid= fork();
    if(pid==0){
      evaluateExpr(expr->left);
      exit(shellStatus);
    }
  }
  else{
    fprintf(stderr, "sorry, this shell is not yet implemented\n");
    shellStatus = 1;
    return shellStatus;
  }
  return shellStatus;
}