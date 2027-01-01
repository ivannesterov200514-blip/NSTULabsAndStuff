package main

import (
	"log"
	"os"
	"os/user"
	"time"
	"github.com/joho/godotenv"
)

type Event struct {
	Agent     string `json:"agent"`
	Host      string `json:"host"`
	Username  string `json:"username"`
	Process   string `json:"process"`
	EventType string `json:"event_type"`
	Severity  string `json:"severity"`
	Timestamp string `json:"timestamp"`
	Message   string `json:"message"`
}

var hostname, username, agentID, token string
var events = make(chan Event, 256)

func addEvent(name, process, kind, severity, message string) {
	event := Event{
		Agent: agentID, Host: hostname, Username: name, Process: process,
		EventType: kind, Severity: severity, Timestamp: time.Now().UTC().Format(time.RFC3339),
		Message: message,
	}
	select {
	case events <- event:
	default:
		log.Println("Очередь заполнена, пропущено событие", kind)
	}
}

func main() {
	godotenv.Load("tok.env")
	token = os.Getenv("HTTP_API_TOKEN")
	
	if token == "" {
		log.Fatal("Задайте HTTP_API_TOKEN")
	}
	var err error
	hostname, err = os.Hostname()

	if err != nil {
		log.Fatal("Ошибка получения имени компьютера: ", err)
	}
	current, err := user.Current()

	if err != nil {
		log.Fatal("Ошибка получения пользователя: ", err)
	}
	username = current.Username
	agentID = os.Getenv("SIEM_AGENT_ID")
	
	if agentID == "" {
		agentID = "agent-" + hostname
	}

	log.Println("Агент", agentID, "запущен от имени", username)
	addEvent(username, "agent", "agent_started", "info", "Агент запущен")
	go sendEvents()
	go heartbeat()
	go watchAuth()
	watchProcesses()
}
