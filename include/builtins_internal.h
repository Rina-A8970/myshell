#pragma once
#include "parser.h"

//builtin-команды

int builtin_cd(ASTNode *node);
int builtin_pwd(ASTNode *node);
int builtin_echo(ASTNode *node);
int builtin_exit(ASTNode *node);
int builtin_help(ASTNode *node);
int builtin_history(ASTNode *node);
int builtin_ls(ASTNode *node);

int builtin_jobs(ASTNode *node);
int builtin_fg(ASTNode *node);
int builtin_bg(ASTNode *node);
int builtin_kill(ASTNode *node);


