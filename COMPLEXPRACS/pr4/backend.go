package main

import (
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"os"
	"time"

	"github.com/gin-gonic/gin"
)

var backendClient = http.Client{
	Timeout: 5 * time.Second,
}

func loadTasks(limit int, offset int) (TaskResponse, error) {
	var response TaskResponse

	token := os.Getenv("HTTP_API_TOKEN")

	if token == "" {
		return response, fmt.Errorf("не задан HTTP_API_TOKEN")
	}

	url := fmt.Sprintf("http://127.0.0.1:8081/api/v1/tasks?limit=%d&offset=%d", limit, offset)

	req, err := http.NewRequest("GET", url, nil)

	if err != nil {
		return response, err
	}

	req.Header.Set("Authorization", "Bearer "+token)

	resp, err := backendClient.Do(req)

	if err != nil {
		return response, err
	}

	defer resp.Body.Close()

	if resp.StatusCode != 200 {
		return response, fmt.Errorf("сервер вернул код %d", resp.StatusCode)
	}

	body, err := io.ReadAll(resp.Body)

	if err != nil {
		return response, err
	}

	err = json.Unmarshal(body, &response)

	if err != nil {
		return response, err
	}

	return response, nil
}

func getTasks(c *gin.Context) {
	response, err := loadTasks(50, 0)

	if err != nil {
		c.JSON(502, gin.H{"error": "Ошибка получения задач"})
		return
	}

	c.JSON(200, response)
}
