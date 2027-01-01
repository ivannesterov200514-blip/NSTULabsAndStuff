package main

import (
	"fmt"
	"log"
	"os"
	"strconv"
	"strings"
	"syscall"
	"time"
)

// Сравниваем PID и время запуска, т.к. Linux повторно использует PID
type Process struct {
	PID   int
	Start string
}

func readProcesses() (map[Process]string, error) {
	list := make(map[Process]string)
	entries, err := os.ReadDir("/proc")

	if err != nil {
		return nil, err
	}

	for _, entry := range entries {
		pid, err := strconv.Atoi(entry.Name())
		if err != nil || pid == os.Getpid() {
			continue
		}
		path := "/proc/" + entry.Name()
		info, err := os.Stat(path)

		if err != nil {
			continue
		}
		stat, ok := info.Sys().(*syscall.Stat_t)

		if !ok || stat.Uid != uint32(os.Getuid()) {
			continue
		}
		data, err := os.ReadFile(path + "/stat")

		if err != nil {
			continue
		}
		line := string(data)
		left := strings.Index(line, "(")
		right := strings.LastIndex(line, ")")

		if left < 0 || right <= left {
			continue
		}
		fields := strings.Fields(line[right+1:])
		// Первое поле после имени - состояние, двадцатое - время запуска
		if len(fields) < 20 || fields[0] == "Z" {
			continue
		}
		name := line[left+1 : right]
		
		if fields[1] == strconv.Itoa(os.Getpid()) && (name == "journalctl" || name == "tail") {
			continue
		}
		list[Process{pid, fields[19]}] = name
	}
	return list, nil
}

func compareProcesses(old, current map[Process]string) {
	for p, name := range current {
		if _, ok := old[p]; !ok {
			addEvent(username, name, "process_started", "info", fmt.Sprintf("Запущен процесс %s (PID %d)", name, p.PID))
		}
	}
	for p, name := range old {
		if _, ok := current[p]; !ok {
			addEvent(username, name, "process_stopped", "info", fmt.Sprintf("Завершён процесс %s (PID %d)", name, p.PID))
		}
	}
}

func watchProcesses() {
	old, err := readProcesses()
	if err != nil {
		log.Fatal("Не удалось прочитать /proc: ", err)
	}
	for {
		time.Sleep(5 * time.Second)
		current, err := readProcesses()
		if err != nil {
			log.Println("Ошибка чтения процессов:", err)
			continue
		}
		compareProcesses(old, current)
		old = current
	}
}
