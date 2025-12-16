#pragma once
/*
 * builtins_internal.h
 *
 * Internal glue for builtin implementation units.
 * Only builtins_dispatch.c should include this header.
 */

#include "parser.h"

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
