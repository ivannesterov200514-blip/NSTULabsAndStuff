package main

import (
    "log"
    "net/http"
    "os"
    "github.com/gin-gonic/gin"
)

func authMiddleware() gin.HandlerFunc {
    login := os.Getenv("SIEM_LOGIN")
    password := os.Getenv("SIEM_PASSWORD")

    if login == "" || password == "" {
        log.Fatal("Задайте SIEM_LOGIN и SIEM_PASSWORD")
    }

    return gin.BasicAuth(gin.Accounts{login: password})
}

func currentUser(c *gin.Context) {
    login := c.GetString(gin.AuthUserKey)
    c.JSON(http.StatusOK, gin.H{"login": login})
}