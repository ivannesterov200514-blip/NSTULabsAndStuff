package main

import (
	"encoding/json"
	"log"
	"net/http"
	"os"
	"strconv"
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
    filtered, err := filterEvents(events, c)

    if err != nil {
        c.JSON(400, gin.H{"error": err.Error()})
        return
    }
    response, err := paginateEvents(filtered, c)

    if err != nil {
        c.JSON(400, gin.H{"error": err.Error()})
        return
    }
    c.JSON(200, response)
}

func getEventByID(c *gin.Context) {
    id := c.Param("id")
    number, err := strconv.ParseUint(id, 10, 64)

    if err != nil || number == 0 || len(id) > 20 {
        c.JSON(400, gin.H{"error": "Некорректный ID события"})
        return
    }

    token := os.Getenv("HTTP_API_TOKEN")
    if token == "" {
        c.JSON(500, gin.H{"error": "Не задан HTTP_API_TOKEN"})
        return
    }

    id = strconv.FormatUint(number, 10)
    url := "http://127.0.0.1:8081/api/v1/tasks/" + id
    req, err := http.NewRequestWithContext(c.Request.Context(), "GET", url, nil)

    if err != nil {
        c.JSON(500, gin.H{"error": "Ошибка создания запроса"})
        return
    }

    req.Header.Set("Authorization", "Bearer "+token)
    resp, err := backendClient.Do(req)

    if err != nil {
        c.JSON(502, gin.H{"error": "Ошибка подключения к серверу"})
        return
    }
    defer resp.Body.Close()

    if resp.StatusCode == 404 {
        c.JSON(404, gin.H{"error": "Событие не найдено"})
        return
    }
    if resp.StatusCode != 200 {
        c.JSON(502, gin.H{"error": "Ошибка получения задачи"})
        return
    }

    var task Task
    err = json.NewDecoder(resp.Body).Decode(&task)
    if err != nil || task.ID != id {
        c.JSON(502, gin.H{"error": "Некорректный ответ сервера"})
        return
    }
    if task.Type != "security_event" {
        c.JSON(404, gin.H{"error": "Событие не найдено"})
        return
    }

    var event Event
    err = json.Unmarshal([]byte(task.Payload), &event)
    if err != nil || event.EventType == "" {
        c.JSON(502, gin.H{"error": "Ошибка разбора события"})
        return
    }
    event.ID = task.ID
    c.JSON(200, event)
}