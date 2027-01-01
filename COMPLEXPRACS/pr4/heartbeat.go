package main

import (
	"os"
	"sync"
	"time"

	"github.com/gin-gonic/gin"
)

type AgentInfo struct {
	Agent    string    `json:"agent"`
	Host     string    `json:"host"`
	LastSeen time.Time `json:"last_seen"`
}

var agents = make(map[string]AgentInfo)
var agentsMutex sync.Mutex

func receiveHeartbeat(c *gin.Context) {
	token := os.Getenv("HTTP_API_TOKEN")
	if token == "" || c.GetHeader("Authorization") != "Bearer "+token {
		c.JSON(401, gin.H{"error": "Неверный токен агента"})
		return
	}
	var info AgentInfo

	if c.ShouldBindJSON(&info) != nil || info.Agent == "" || info.Host == "" {
		c.JSON(400, gin.H{"error": "Укажите agent и host"})
		return
	}
	info.LastSeen = time.Now().UTC()
	agentsMutex.Lock()
	agents[info.Agent] = info
	agentsMutex.Unlock()
	c.JSON(200, gin.H{"status": "ok"})
}

func activeAgents() []AgentInfo {
	result := []AgentInfo{}
	agentsMutex.Lock()
	defer agentsMutex.Unlock()
	
	for id, info := range agents {
		if time.Since(info.LastSeen) > 90*time.Second {
			delete(agents, id)
			continue
		}
		result = append(result, info)
	}
	return result
}

func getAgents(c *gin.Context) {
	c.JSON(200, activeAgents())
}

func registerAgents(server *gin.Engine) {
	server.POST("/api/heartbeat", receiveHeartbeat)
	server.GET("/api/agents", authMiddleware(), getAgents)
}
