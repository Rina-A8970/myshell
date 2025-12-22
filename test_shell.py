#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
Integration test runner for a custom Unix-like shell (semester project).

Covers:
- prompt (basic sync)
- comments '#'
- quotes & escaping
- redirections > >> < &> &>>
- pipes | |&
- command lists ; && || &
- builtins cd/pwd/help/echo/exit
- job control (basic smoke)
- optional: history (history builtin + history file)
- optional: line editing (smoke)

This runner uses robust "END marker" synchronization because many student shells
print prompts early or spam prompt while typing.
"""

import argparse
import os
import re
import shlex
import shutil
import signal
import sys
import tempfile
import time
from dataclasses import dataclass
from typing import Callable, List, Optional, Pattern

import pexpect


# ----------------------------
# Helpers / Assertions
# ----------------------------

CTRL_RE = re.compile(r"[\x00-\x1f\x7f-\x9f]+")

ANSI_RE = re.compile(
    r"""
    \x1B  # ESC
    (?:   # 7-bit C1 Fe (except CSI)
        [@-Z\\-_]
    |     # or [ for CSI, followed by parameters and a final byte
        \[
        [0-?]*  # Parameter bytes
        [ -/]*  # Intermediate bytes
        [@-~]   # Final byte
    )
    """,
    re.VERBOSE,
)

def strip_ansi(s: str) -> str:
    return ANSI_RE.sub("", s)

CTRL_RE = re.compile(r"[\x00-\x1f\x7f-\x9f]+")

def strip_control_chars(s: str) -> str:
    return CTRL_RE.sub("", s)

def clean_output(s: str) -> str:
    s = norm(s)
    s = strip_ansi(s)
    s = strip_control_chars(s)
    return s


class TestFail(Exception):
    pass


def die(msg: str) -> None:
    raise TestFail(msg)


def assert_true(cond: bool, msg: str) -> None:
    if not cond:
        die(msg)


def assert_in(needle: str, haystack: str, msg: str) -> None:
    if needle not in haystack:
        die(f"{msg}\nExpected to find: {needle!r}\nIn output:\n{haystack}")


def assert_re(pattern: Pattern[str], text: str, msg: str) -> None:
    if not pattern.search(text):
        die(f"{msg}\nExpected regex: {pattern.pattern}\nIn output:\n{text}")


def norm(s: str) -> str:
    return (s or "").replace("\r\n", "\n").replace("\r", "\n")


def strip_echoed_input(out: str, sent_line: str) -> str:
    """
    Remove a common pattern where the terminal/shell echoes the entered line
    as the first output line.
    """
    out = norm(out)
    sent_line = sent_line.rstrip("\n")
    lines = out.split("\n")

    if lines:
        l0 = lines[0].strip()
        s0 = sent_line.strip()
        if l0 == s0:
            lines = lines[1:]

    return "\n".join(lines).lstrip("\n")


# If your shell prints prompt repeatedly while typing, we'll see lines like:
#   name@HOST:dir$ e
#   name@HOST:dir$ ec
# etc. We drop those lines.
PROMPT_NOISE_RE = re.compile(r"^[^\n]*\$\s.*$")

def strip_prompt_noise(out: str) -> str:
    lines = norm(out).split("\n")
    cleaned: List[str] = []
    for ln in lines:
        if PROMPT_NOISE_RE.match(ln):
            continue
        cleaned.append(ln)
    return "\n".join(cleaned).strip("\n")


# ----------------------------
# Shell Session wrapper
# ----------------------------

@dataclass
class ShellConfig:
    shell_path: str
    timeout: float
    tmpdir: str
    env: dict
    prompt_regex: Pattern[str]


class ShellSession:
    def __init__(self, cfg: ShellConfig):
        self.cfg = cfg
        self.child = pexpect.spawn(
            cfg.shell_path,
            env=cfg.env,
            encoding="utf-8",
            timeout=cfg.timeout,
            echo=False,
        )
        self._expect_prompt()

    def _expect_prompt(self) -> None:
        try:
            self.child.expect(self.cfg.prompt_regex)
        except pexpect.TIMEOUT:
            out = norm(self.child.before or "")
            die(
                "Не дождался prompt. Либо shell не интерактивный, либо формат prompt не тот.\n"
                f"Ожидаемый regex: {self.cfg.prompt_regex.pattern}\n"
                f"Получено до таймаута:\n{out}"
            )

    def sendline(self, line: str) -> None:
        self.child.sendline(line)

    def send(self, s: str) -> None:
        self.child.send(s)

    def send_control(self, ch: str) -> None:
        self.child.sendcontrol(ch)

    def before(self) -> str:
        return norm(self.child.before or "")

    def run(self, line: str, expect_prompt: bool = True) -> str:
        """
        Robust synchronization:
        Append a unique marker and wait for it, then wait for prompt.
        Capture output both before the marker and between marker and prompt,
        because some shells flush output late.
        """
        if not expect_prompt:
            self.sendline(line)
            return ""

        cmd = line.strip()
        if cmd == "exit":
            self.sendline(line)
            return ""

        import uuid
        token = f"__SHELL_TEST_END_{uuid.uuid4().hex}__"
        wrapped = f"{line}; echo {token}"

        self.sendline(wrapped)

        # Part 1: everything before token
        try:
            self.child.expect(token)
        except pexpect.TIMEOUT:
            raw = norm(self.child.before or "")
            die(
                "Не дождался маркера окончания команды.\n"
                f"Команда: {line!r}\n"
                f"Ожидаемый маркер: {token}\n"
                f"Получено до таймаута:\n{raw}"
            )
        part1 = norm(self.child.before or "")

        # Part 2: everything after token until next prompt
        self._expect_prompt()
        part2 = norm(self.child.before or "")

        raw_out = part1 + "\n" + part2

        out = strip_echoed_input(raw_out, wrapped)
        out = strip_prompt_noise(out)
        return out


    def run_and_expect(self, line: str, expected_substr: str) -> str:
        out = self.run(line)
        assert_in(expected_substr, out, f"Команда {line!r} не дала ожидаемый вывод.")
        return out

    def close(self) -> None:
        if self.child.isalive():
            try:
                self.child.sendline("exit")
                self.child.expect(pexpect.EOF)
            except Exception:
                try:
                    self.child.kill(signal.SIGKILL)
                except Exception:
                    pass


# ----------------------------
# Test cases
# ----------------------------

@dataclass
class TestCase:
    name: str
    fn: Callable[[ShellSession], None]


def t_prompt_basic(sh: ShellSession) -> None:
    out = sh.run("echo PROMPT_CHECK")
    assert_in("PROMPT_CHECK", out, "echo не работает или вывод не попал в output.")



def t_comments(sh: ShellSession) -> None:
    out = sh.run('echo hello # this is a comment')
    assert_in("hello", out, "Комментарий после # не должен ломать команду.")

    out2 = clean_output(sh.run('# full line comment'))
    assert_true(out2.strip() == "", "Полнострочный комментарий не должен печатать вывод.")



def t_quotes_and_escaping(sh: ShellSession) -> None:
    sh.run_and_expect(r'echo "a b c"', "a b c")
    sh.run_and_expect(r"echo 'a b c'", "a b c")

    out = sh.run(r'echo "x\"y"')
    assert_in('x"y', out, 'Экранирование \\" внутри двойных кавычек не работает.')

    out2 = sh.run(r"echo a\ b")
    assert_in("a b", out2, r"Экранирование пробела a\ b не работает.")


def t_redirections(sh: ShellSession) -> None:
    td = sh.cfg.tmpdir
    f1 = os.path.join(td, "out1.txt")
    f2 = os.path.join(td, "out2.txt")
    f3 = os.path.join(td, "in1.txt")
    with open(f3, "w", encoding="utf-8") as w:
        w.write("INPUT_LINE\n")

    sh.run(f'echo AAA > {shlex.quote(f1)}')
    out = sh.run(f'cat < {shlex.quote(f1)}')
    assert_in("AAA", out, "Редирект > или < не работает (ожидали AAA).")

    sh.run(f'echo BBB >> {shlex.quote(f1)}')
    out2 = sh.run(f'cat < {shlex.quote(f1)}')
    assert_in("AAA", out2, "После >> пропала первая строка (не должно).")
    assert_in("BBB", out2, "Редирект >> не добавил строку.")

    sh.run(f'nonexistent_command &> {shlex.quote(f2)}')
    out3 = sh.run(f'cat < {shlex.quote(f2)}')
    assert_true(len(out3.strip()) > 0, "&> не перенаправил stderr в файл (файл пуст).")

    sh.run(f'nonexistent_command &>> {shlex.quote(f2)}')
    out4 = sh.run(f'wc -l < {shlex.quote(f2)}')
    assert_true(re.search(r"\b[2-9]\d*\b", out4) is not None, "&>> похоже не добавляет в конец.")


def t_pipes(sh: ShellSession) -> None:
    out = sh.run(r'printf "a\nb\n" | wc -l')
    assert_re(re.compile(r"\b2\b"), out, "Pipe '|' не работает (ожидали 2 строки).")

    out2 = sh.run(r'nonexistent_command |& wc -c')
    assert_true(re.search(r"\b[1-9]\d*\b", out2) is not None, "|& не прокинул stderr в pipe (ожидали ненулевой размер).")


def t_command_lists(sh: ShellSession) -> None:
    out = sh.run(r'echo ONE; echo TWO')
    assert_in("ONE", out, "Разделитель ';' не отработал первую команду.")
    assert_in("TWO", out, "Разделитель ';' не отработал вторую команду.")

    out2 = sh.run(r'true && echo OK')
    assert_in("OK", out2, "&& не запускает правую команду после успеха.")

    out3 = sh.run(r"sh -c 'exit 1' || echo FALLBACK")
    assert_in("FALLBACK", out3, "|| не запускает правую команду после неуспеха слева.")

    # IMPORTANT: use sh -c exit 1 to avoid relying on /bin/false existence
    out4 = sh.run(r"sh -c 'exit 1' && echo NOPE")
    assert_true("NOPE" not in out4, "&& не должен выполнять правую команду при ошибке слева.")


def t_builtins_pwd_cd_echo_help(sh: ShellSession) -> None:
    td = sh.cfg.tmpdir
    sub = os.path.join(td, "dir")
    os.makedirs(sub, exist_ok=True)

    out = sh.run("pwd")
    assert_true(len(out.strip()) > 0, "builtin pwd не выводит путь.")

    sh.run(f"cd {shlex.quote(sub)}")
    out2 = sh.run("pwd")
    assert_in(sub, out2, "builtin cd/pwd не сменили директорию.")

    out3 = sh.run('echo "hi"')
    assert_in("hi", out3, "builtin echo не работает.")

    out4 = sh.run("help")
    assert_true(len(out4.strip()) > 0, "builtin help пустой/не печатает справку.")
    assert_true(any(x in out4 for x in ["cd", "pwd", "echo", "exit"]), "help не содержит ожидаемых builtins.")


def t_job_control_basic(sh: ShellSession) -> None:
    sh.run("sleep 2 &")
    out2 = sh.run("jobs")
    assert_true(len(out2.strip()) > 0, "jobs не выводит список (или фоновые задачи не регистрируются).")

    sh.run("fg")

    sh.run("sleep 10 &")
    outj = sh.run("jobs")
    m = re.search(r"\[(\d+)\]", outj)
    if m:
        jid = m.group(1)
        sh.run(f"kill %{jid}")
    else:
        sh.run("jobs")

    time.sleep(0.2)
    sh.run("jobs")


def t_history_file_and_builtin(sh: ShellSession) -> None:
    home = sh.cfg.env.get("HOME", "")
    hist_path = os.path.join(home, ".my_shell_history")

    sh.run("echo HIST1")
    sh.run("echo HIST2")
    out = sh.run("history")

    # With marker-wrapping, history lines include "echo HIST1; echo __TOKEN__"
    assert_in("HIST1", out, "history не содержит HIST1.")
    assert_in("HIST2", out, "history не содержит HIST2.")

    assert_true(os.path.exists(hist_path), f"Файл истории не создан: {hist_path}")
    with open(hist_path, "r", encoding="utf-8", errors="ignore") as r:
        data = r.read()
    assert_true(("HIST1" in data) and ("HIST2" in data), "Файл истории не содержит HIST1/HIST2.")


def t_line_editing_smoke(sh: ShellSession) -> None:
    """
    Try both common erase chars: DEL (0x7f) and BS (0x08).
    Smoke-level: ensure the command executes and prints something plausible.
    """
    # Attempt 1: DEL
    sh.send("echo ABC")
    sh.send("\x7f")
    sh.send("D")
    sh.sendline("")
    sh._expect_prompt()
    out1 = strip_prompt_noise(sh.before())
    out1 = strip_control_chars(out1)

    if ("ABCD" in out1) or ("ABD" in out1) or ("ABC" in out1) or ("D" in out1):
        return

    # Attempt 2: Backspace
    sh.send("echo ABC")
    sh.send("\b")
    sh.send("D")
    sh.sendline("")
    sh._expect_prompt()
    out2 = strip_prompt_noise(sh.before())
    out2 = strip_control_chars(out2)

    assert_true(
        ("ABCD" in out2) or ("ABD" in out2) or ("ABC" in out2) or ("D" in out2),
        "После ввода с backspace/DEL команда не отработала (smoke)."
    )



# ----------------------------
# Runner
# ----------------------------

def build_prompt_regex() -> Pattern[str]:
    # Tolerant prompt matcher: last line ending with '$' (optional space)
    return re.compile(r"(?:^|\n)[^\n]*\$\s*")


def make_env(tmp_home: str) -> dict:
    env = os.environ.copy()
    env["HOME"] = tmp_home
    env.setdefault("USER", "testuser")
    env.setdefault("LOGNAME", env.get("USER", "testuser"))
    env["LC_ALL"] = "C"
    env["LANG"] = "C"
    return env


def run_tests(shell_path: str, timeout: float, keep_tmp: bool) -> int:
    if not os.path.exists(shell_path) or not os.access(shell_path, os.X_OK):
        print(f"[FATAL] Shell executable not found or not executable: {shell_path}", file=sys.stderr)
        return 2

    tmpdir = tempfile.mkdtemp(prefix="shell_tests_")
    tmp_home = os.path.join(tmpdir, "home")
    os.makedirs(tmp_home, exist_ok=True)

    cfg = ShellConfig(
        shell_path=shell_path,
        timeout=timeout,
        tmpdir=tmpdir,
        env=make_env(tmp_home),
        prompt_regex=build_prompt_regex(),
    )

    tests: List[TestCase] = [
        TestCase("prompt_basic", t_prompt_basic),
        TestCase("comments", t_comments),
        TestCase("quotes_and_escaping", t_quotes_and_escaping),
        TestCase("redirections", t_redirections),
        TestCase("pipes", t_pipes),
        TestCase("command_lists", t_command_lists),
        TestCase("builtins_pwd_cd_echo_help", t_builtins_pwd_cd_echo_help),
        TestCase("job_control_basic", t_job_control_basic),
        TestCase("history_file_and_builtin", t_history_file_and_builtin),
        TestCase("line_editing_smoke", t_line_editing_smoke),
    ]

    passed = 0
    failed = 0
    sh: Optional[ShellSession] = None

    try:
        sh = ShellSession(cfg)
        for tc in tests:
            try:
                tc.fn(sh)
                print(f"[PASS] {tc.name}")
                passed += 1
            except TestFail as e:
                print(f"[FAIL] {tc.name}: {e}")
                try:
                    if sh is not None and sh.child.isalive():
                        print("------ last buffer (before) ------")
                        print(strip_prompt_noise(sh.before()))
                        print("----------------------------------")
                except Exception:
                    pass
                failed += 1
            except Exception as e:
                print(f"[ERROR] {tc.name}: Unexpected exception: {type(e).__name__}: {e}")
                failed += 1

        # Separate exit test
        try:
            sh2 = ShellSession(cfg)
            sh2.sendline("exit")
            sh2.child.expect(pexpect.EOF)
            print("[PASS] exit")
            passed += 1
        except Exception as e:
            print(f"[FAIL] exit: {e}")
            failed += 1
        finally:
            try:
                sh2.close()
            except Exception:
                pass

    finally:
        if sh is not None:
            try:
                sh.close()
            except Exception:
                pass
        if keep_tmp:
            print(f"[INFO] Kept tmpdir: {tmpdir}")
        else:
            shutil.rmtree(tmpdir, ignore_errors=True)

    print(f"\nRESULT: passed={passed} failed={failed}")
    return 0 if failed == 0 else 1


def main() -> int:
    ap = argparse.ArgumentParser(description="Integration tests for custom shell (REPL).")
    ap.add_argument("--shell", required=True, help="Path to your shell executable (e.g., ./my_shell)")
    ap.add_argument("--timeout", type=float, default=3.5, help="pexpect timeout in seconds (default: 3.5)")
    ap.add_argument("--keep-tmp", action="store_true", help="Keep temporary directory for debugging.")
    args = ap.parse_args()
    return run_tests(args.shell, args.timeout, args.keep_tmp)


if __name__ == "__main__":
    sys.exit(main())
