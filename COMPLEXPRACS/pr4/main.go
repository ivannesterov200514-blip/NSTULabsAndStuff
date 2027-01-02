package main

import (
	"net/http"
	"github.com/joho/godotenv"
	"github.com/gin-gonic/gin"
)

func healthLive(c *gin.Context) {
	c.JSON(http.StatusOK, gin.H{"status": "ok"})
}

func main() {
	godotenv.Load("tok.env")
	server := gin.Default()
	registerAgents(server)
	registerPages(server)

	server.GET("/health/live", healthLive)
	server.GET("/api/me", authMiddleware(), currentUser)
	server.GET("/api/tasks", authMiddleware(), getTasks)
	server.GET("/api/events", authMiddleware(), getEvents)
	server.GET("/api/events/export", authMiddleware(), exportEvents)
	server.GET("/api/events/:id", authMiddleware(), getEventByID)
	server.GET("/api/dashboard", authMiddleware(), getDashboard)
	server.Run("127.0.0.1:8082")
}
