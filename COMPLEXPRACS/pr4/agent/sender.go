package main

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"log"
	"net/http"
	"time"
)

const tasksURL = "http://127.0.0.1:8081/api/v1/tasks"
const heartbeatURL = "http://127.0.0.1:8082/api/heartbeat"

var client = http.Client{Timeout: 5 * time.Second}

type Task struct {
	Type     string `json:"type"`
	Payload  string `json:"payload"`
	Priority int    `json:"priority"`
}

func post(url string, data any, expected int) error {
	body, err := json.Marshal(data)
	if err != nil {
		return err
	}
	req, err := http.NewRequest("POST", url, bytes.NewReader(body))

	if err != nil {
		return err
	}
	req.Header.Set("Authorization", "Bearer "+token)
	req.Header.Set("Content-Type", "application/json")
	resp, err := client.Do(req)

	if err != nil {
		return err
	}
	defer resp.Body.Close()
	io.Copy(io.Discard, resp.Body)
	
	if resp.StatusCode != expected {
		return fmt.Errorf("код HTTP %d", resp.StatusCode)
	}
	return nil
}

func sendEvent(event Event) error {
	payload, err := json.Marshal(event)
	if err != nil {
		return err
	}
	task := Task{Type: "security_event", Payload: string(payload), Priority: 0}
	return post(tasksURL, task, http.StatusCreated)
}

func sendEvents() {
	for event := range events {
		err := sendEvent(event)
		if err != nil {
			log.Println("Ошибка отправки события", event.EventType, err)
			continue
		}
		log.Println("Отправлено:", event.EventType, event.Process)
	}
}

func heartbeat() {
	data := map[string]string{"agent": agentID, "host": hostname}
	for {
		err := post(heartbeatURL, data, http.StatusOK)
		if err != nil {
			log.Println("Ошибка сигнала активности:", err)
		}
		time.Sleep(30 * time.Second)
	}
}
