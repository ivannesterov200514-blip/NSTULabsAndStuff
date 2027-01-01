package main

import (
    "log"
    "time"
    "github.com/gin-gonic/gin"
	"sort"
)

func buildDashboard(events []Event) Dashboard {
    var dashboard Dashboard

    dashboard.Agents = activeAgents()
    dashboard.Hosts = make(map[string]int)
    dashboard.EventTypes = make(map[string]int)
    dashboard.Severity = make(map[string]int)
    dashboard.Users = make(map[string]int)
    dashboard.Processes = make(map[string]int)

    now := time.Now()
    start := now.Add(-24 * time.Hour)

    dashboard.LastLogins = getLastLogins(events)
    dashboard.HourlyEvents = getHourlyEvents(events, now)

    for _, event := range events {
        eventTime, err := time.Parse(time.RFC3339, event.Timestamp)

        if err != nil {
            continue
        }
        if eventTime.Before(start) || eventTime.After(now) {
            continue
        }
		
        dashboard.Hosts[event.Host]++
        dashboard.EventTypes[event.EventType]++
        dashboard.Severity[event.Severity]++
        dashboard.Users[event.Username]++
        dashboard.Processes[event.Process]++
    }
    return dashboard
}

func getDashboard(c *gin.Context) {
    events, err := loadEvents()

    if err != nil {
        log.Println(err)
        c.JSON(502, gin.H{"error": "Ошибка получения событий"})
        return
    }
    dashboard := buildDashboard(events)
    c.JSON(200, dashboard)
}

func getLastLogins(events []Event) []Event {
    logins := []Event{}

    for _, event := range events {
        if event.EventType == "login_success" || event.EventType == "login_failed" {
            _, err := time.Parse(time.RFC3339, event.Timestamp)
            if err == nil {
                logins = append(logins, event)
            }
        }
    }
    sort.SliceStable(logins, func(i, j int) bool {
        first, _ := time.Parse(time.RFC3339, logins[i].Timestamp)
        second, _ := time.Parse(time.RFC3339, logins[j].Timestamp)

        return first.After(second)
    })
    if len(logins) > 10 {
        logins = logins[:10]
    }
    return logins
}

func getHourlyEvents(events []Event, now time.Time) []HourStats {
    hours := make([]HourStats, 24)
    start := now.Add(-24 * time.Hour)

    for i := 0; i < 24; i++ {
        hour := start.Add(time.Duration(i) * time.Hour)

        hours[i].Hour = hour.Format("15:04")
        hours[i].Count = 0
    }

    for _, event := range events {
        eventTime, err := time.Parse(time.RFC3339, event.Timestamp)

        if err != nil {
            continue
        }
        if eventTime.Before(start) || eventTime.After(now) {
            continue
        }
        index := int(eventTime.Sub(start) / time.Hour)

        if index == 24 {
            index = 23
        }
        hours[index].Count++
    }
    return hours
}