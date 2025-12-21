CC      ?= cc
CFLAGS  ?= -D_POSIX_C_SOURCE=200809L -std=c11 -Wall -Wextra -Wpedantic -O2 -g
LDFLAGS ?=
LDLIBS  ?=

SRCDIR  := src
INCDIR  := include
OBJDIR  := build

SHELL_BIN := myshell

# include path + auto-deps for headers (including jobctl_internal.h/job_internal.h)
CFLAGS += -I$(INCDIR) -MMD -MP

# --- sources for myshell ---
SHELL_SRCS := \
  $(SRCDIR)/main.c \
  $(SRCDIR)/shell.c \
  $(SRCDIR)/prompt.c \
  \
  $(SRCDIR)/parse/lexer.c \
  $(SRCDIR)/parse/parser.c \
  $(SRCDIR)/parse/ast.c \
  $(SRCDIR)/parse/ast_print.c \
  \
  $(SRCDIR)/exec/common.c \
  $(SRCDIR)/exec/dispatch.c \
  $(SRCDIR)/exec/redir.c \
  $(SRCDIR)/exec/simple.c \
  $(SRCDIR)/exec/pipeline.c \
  $(SRCDIR)/exec/compound.c \
  \
  $(SRCDIR)/builtins/dispatch.c \
  $(SRCDIR)/builtins/util.c \
  $(SRCDIR)/builtins/core.c \
  $(SRCDIR)/builtins/history.c \
  $(SRCDIR)/builtins/ls.c \
  $(SRCDIR)/builtins/jobs.c \
  \
  $(SRCDIR)/input/input.c \
  $(SRCDIR)/input/raw.c \
  $(SRCDIR)/input/term.c \
  $(SRCDIR)/input/history.c \
  \
  $(SRCDIR)/jobctl/core.c \
  $(SRCDIR)/jobctl/reap.c \
  $(SRCDIR)/jobctl/print.c \
  $(SRCDIR)/jobctl/parse.c \
  $(SRCDIR)/jobctl/control.c

SHELL_OBJS := $(SHELL_SRCS:%.c=$(OBJDIR)/%.o)
SHELL_DEPS := $(SHELL_OBJS:.o=.d)

.PHONY: all clean run

all: $(SHELL_BIN)

# --- link ---
$(SHELL_BIN): $(SHELL_OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) $^ $(LDLIBS) -o $@

# --- compile: object files go into build/ mirroring the source tree ---
$(OBJDIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

run: $(SHELL_BIN)
	./$(SHELL_BIN)

clean:
	rm -rf $(OBJDIR) $(SHELL_BIN)

# include auto-generated dependency files if present
-include $(SHELL_DEPS)
