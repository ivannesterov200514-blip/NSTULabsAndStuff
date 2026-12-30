package main

import (
	"encoding/json"
	"log"
    "io"
    "net/http"
    "os"
    "time"
    "github.com/gin-gonic/gin"
)

var backendClient = http.Client{
    Timeout: 5 * time.Second,
}

func getTasks(c *gin.Context) {
    token := os.Getenv("HTTP_API_TOKEN")
    if token == "" {
        c.JSON(500, gin.H{"error": "Не задан HTTP_API_TOKEN"})
        return
    }
    req, err := http.NewRequest("GET", "http://127.0.0.1:8081/api/v1/tasks", nil)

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
    body, err := io.ReadAll(resp.Body)

    if err != nil {
        c.JSON(502, gin.H{"error": "Ошибка чтения ответа"})
        return
    }
    if resp.StatusCode != 200 {
    	c.Data(resp.StatusCode, "application/json", body)
    	return
	}
	var response TaskResponse
	err = json.Unmarshal(body, &response)

	if err != nil {
    	c.JSON(502, gin.H{"error": "Ошибка разбора JSON"})
    	return
	}
log.Println("Количество задач:", response.Pagination.Total)

for _, task := range response.Items {
    log.Println("ID:", task.ID, "Тип:", task.Type, "Приоритет:", task.Priority)
}
	c.JSON(200, response)
}