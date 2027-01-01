package main

import (
	"bufio"
	"log"
	"os"
	"os/exec"
	"regexp"
	"strings"
)

var service = regexp.MustCompile(`(?:^|\s)(sshd-session|sshd|login|gdm-password|sudo)(?:\[[0-9]+\])?:\s+(.*)`)
var sshLogin = regexp.MustCompile(`^(Accepted|Failed) (?:password|publickey|keyboard-interactive/pam) for (?:invalid user )?([^ ]+) from `)
var session = regexp.MustCompile(`session opened for user ([^ (]+)`)
var pamUser = regexp.MustCompile(`(?:^|\s)user=([^ ]+)`)
var sudoUser = regexp.MustCompile(`^([^ :]+)\s*:`)

// В задачу попадают только тип события и имя пользователя, без исходной строки журнала.
func parseAuth(line string) {
	parts := service.FindStringSubmatch(line)
	if parts == nil {
		return
	}
	process := parts[1]
	message := parts[2]
	if strings.HasPrefix(process, "sshd") {
		match := sshLogin.FindStringSubmatch(message)
		if match == nil {
			return
		}
		if match[1] == "Accepted" {
			addEvent(match[2], "sshd", "login_success", "info", "Успешный вход по SSH")
		} else {
			addEvent(match[2], "sshd", "login_failed", "medium", "Неудачная попытка входа по SSH")
		}
		return
	}
	if process == "sudo" {
		match := sudoUser.FindStringSubmatch(message)
		if match == nil {
			return
		}
		if strings.Contains(message, "incorrect password attempt") || strings.Contains(message, "NOT in sudoers") || strings.Contains(message, "command not allowed") {
			addEvent(match[1], process, "sudo_failed", "medium", "Отказ в выполнении sudo")
		} else if strings.Contains(message, "COMMAND=") && strings.Contains(message, "USER=") {
			addEvent(match[1], process, "sudo_success", "low", "Команда разрешена через sudo")
		}
		return
	}
	match := session.FindStringSubmatch(message)
	if match != nil {
		addEvent(match[1], process, "login_success", "info", "Открыт сеанс пользователя")
	} else if strings.Contains(message, "authentication failure") {
		name := "unknown"
		match := pamUser.FindStringSubmatch(message)
		if match != nil {
			name = match[1]
		}
		addEvent(name, process, "login_failed", "medium", "Неудачная попытка входа")
	}
}

func watchAuth() {
	cmd := exec.Command("journalctl", "-f", "-n", "0", "--no-pager", "-o", "short", "-t", "sshd", "-t", "sshd-session", "-t", "sudo", "-t", "login", "-t", "gdm-password")
	file, err := os.Open("/var/log/auth.log")
	if err == nil {
		file.Close()
		cmd = exec.Command("tail", "-n", "0", "-F", "/var/log/auth.log")
	}
	cmd.Stderr = os.Stderr
	out, err := cmd.StdoutPipe()
	if err != nil {
		log.Println("Ошибка чтения журнала:", err)
		return
	}
	if err = cmd.Start(); err != nil {
		log.Println("Не удалось запустить чтение журнала:", err)
		return
	}
	log.Println("Источник авторизаций:", cmd.Path)
	scanner := bufio.NewScanner(out)
	for scanner.Scan() {
		parseAuth(scanner.Text())
	}
	if scanner.Err() != nil {
		log.Println("Ошибка чтения журнала:", scanner.Err())
		cmd.Process.Kill()
	}
	err = cmd.Wait()
	log.Println("Чтение журнала остановлено:", err)
}
