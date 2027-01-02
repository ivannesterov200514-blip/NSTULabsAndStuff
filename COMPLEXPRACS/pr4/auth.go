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

    basic := gin.BasicAuth(gin.Accounts{login: password})

    return func(c *gin.Context) {
        if c.GetHeader("Authorization") == "" && hasSession(c) {
            c.Set(gin.AuthUserKey, login)
            return
        }
        if c.GetHeader("X-Requested-With") == "fetch" && c.GetHeader("Authorization") == "" {
            c.AbortWithStatusJSON(401, gin.H{"error": "Войдите в систему"})
            return
        }
        basic(c)
    }
}

func currentUser(c *gin.Context) {
    login := c.GetString(gin.AuthUserKey)
    c.JSON(http.StatusOK, gin.H{"login": login})
}
// Для формы входа не передаём браузеру вызов встроенного окна Basic Auth.
func requireBasic(c *gin.Context) {
    login, password, ok := c.Request.BasicAuth()
    if !ok || login != os.Getenv("SIEM_LOGIN") || password != os.Getenv("SIEM_PASSWORD") {
        c.AbortWithStatusJSON(401, gin.H{"error": "Неверный логин или пароль"})
    }
}
