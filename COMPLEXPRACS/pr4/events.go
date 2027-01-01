package main

import (
	"encoding/json"
	"log"

	"github.com/gin-gonic/gin"
)

func parseEvents(tasks []Task) []Event {
	events := []Event{}
	for _, task := range tasks {
		if task.Type != "security_event" {
			continue
		}
		var event Event
		err := json.Unmarshal([]byte(task.Payload), &event)

		if err != nil {
			log.Println("Ошибка разбора события с ID:", task.ID)
			continue
		}
		event.ID = task.ID
		events = append(events, event)
	}
	return events
}

func loadEvents() ([]Event, error) {
	events := []Event{}
	limit := 200
	offset := 0

	for {
		response, err := loadTasks(limit, offset)

		if err != nil {
			return nil, err
		}
		pageEvents := parseEvents(response.Items)
		events = append(events, pageEvents...)

		if !response.Pagination.HasMore {
			break
		}
		offset += limit
	}
	return events, nil
}

func getEvents(c *gin.Context) {
	events, err := loadEvents()

	if err != nil {
		log.Println(err)
		c.JSON(502, gin.H{"error": "Ошибка получения событий"})
		return
	}
	c.JSON(200, events)
}
