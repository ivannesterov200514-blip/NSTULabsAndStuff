package main

import (
    "bytes"
    "encoding/csv"
    "log"
    "strings"
    "github.com/gin-gonic/gin"
)

func exportEvents(c *gin.Context) {
    format := c.DefaultQuery("format", "json")

    if format != "json" && format != "csv" {
        c.JSON(400, gin.H{"error": "Допустимые форматы экспорта: json и csv"})
        return
    }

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
    if format == "json" {
        c.Header("Content-Disposition", "attachment; filename=events.json")
        c.IndentedJSON(200, filtered)
        return
    }

    data, err := makeCSV(filtered)
    if err != nil {
        c.JSON(500, gin.H{"error": "Ошибка создания CSV"})
        return
    }
    c.Header("Content-Disposition", "attachment; filename=events.csv")
    c.Data(200, "text/csv; charset=utf-8", data)
}

func csvText(value string) string {
    text := strings.TrimSpace(value)
    if text != "" && strings.ContainsAny(text[:1], "=+-@") {
        return "'" + value
    }
    return value
}

func makeCSV(events []Event) ([]byte, error) {
    var buffer bytes.Buffer
    buffer.WriteString("\xEF\xBB\xBF") // Метка UTF-8 для Excel
    writer := csv.NewWriter(&buffer)
    writer.Comma = ';'

    header := []string{"id", "agent", "host", "username", "process", "event_type", "severity", "timestamp", "message"}
    err := writer.Write(header)
    if err != nil {
        return nil, err
    }

    for _, event := range events {
        row := []string{event.ID, event.Agent, event.Host, event.Username, event.Process, event.EventType, event.Severity, event.Timestamp, event.Message}
        for i, value := range row {
            row[i] = csvText(value)
        }
        err = writer.Write(row)
        if err != nil {
            return nil, err
        }
    }
    writer.Flush()
    return buffer.Bytes(), writer.Error()
}