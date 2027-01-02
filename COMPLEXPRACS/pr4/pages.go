package main

import (
    "crypto/rand"
    "encoding/hex"
    "net/http"
    "sync"
    "time"
    "github.com/gin-gonic/gin"
)

var sessions = make(map[string]time.Time)
var sessionMutex sync.Mutex

func hasSession(c *gin.Context) bool {
    id, err := c.Cookie("siem_session")
    if err != nil {
        return false
    }
    sessionMutex.Lock()
    defer sessionMutex.Unlock()
    return time.Now().Before(sessions[id])
}

// requireBasic уже проверил логин и пароль через Basic Auth.
func startSession(c *gin.Context) {
    data := make([]byte, 32)
    if _, err := rand.Read(data); err != nil {
        c.JSON(500, gin.H{"error": "Ошибка создания сессии"})
        return
    }
    id := hex.EncodeToString(data)
    old, _ := c.Cookie("siem_session")
    now := time.Now()

    sessionMutex.Lock()
    delete(sessions, old)
    for key, expires := range sessions {
        if now.After(expires) {
            delete(sessions, key)
        }
    }
    sessions[id] = now.Add(8 * time.Hour)
    sessionMutex.Unlock()

    c.SetSameSite(http.SameSiteStrictMode)
    c.SetCookie("siem_session", id, 28800, "/", "", c.Request.TLS != nil, true)
    c.Status(204)
}

func logout(c *gin.Context) {
    id, _ := c.Cookie("siem_session")
    sessionMutex.Lock()
    delete(sessions, id)
    sessionMutex.Unlock()
    c.SetCookie("siem_session", "", -1, "/", "", c.Request.TLS != nil, true)
    c.Redirect(303, "/login")
}

func showPage(c *gin.Context) {
    c.Header("Cache-Control", "no-store")
    path := c.Request.URL.Path
    if !hasSession(c) {
        if path == "/login" {
            c.HTML(200, "login.html", nil)
        } else {
            c.Redirect(303, "/login")
        }
        return
    }
    if path == "/" || path == "/login" {
        c.Redirect(303, "/dashboard")
        return
    }
    c.HTML(200, path[1:]+".html", path)
}

func registerPages(server *gin.Engine) {
    server.LoadHTMLGlob("templates/*.html")
    server.Static("/static", "./static")
    server.GET("/", showPage)
    server.GET("/login", showPage)
    server.GET("/dashboard", showPage)
    server.GET("/events", showPage)
    server.POST("/api/login", requireBasic, startSession)
    server.POST("/logout", logout)
}
