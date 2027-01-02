package main

import (
    "strings"
    "regexp"
    "github.com/gin-gonic/gin"
	"time"
	"fmt"
	"strconv"
)

func filterEvents(events []Event, c *gin.Context) ([]Event, error) {
    result := []Event{}
    agent := c.Query("agent")
    host := c.Query("host")
    username := c.Query("username")
    process := c.Query("process")
    eventType := c.Query("event_type")
    severity := c.Query("severity")
    search := c.Query("search")
    regex := c.Query("regex")

	from := c.Query("from")
	to := c.Query("to")

	var startTime time.Time
	var endTime time.Time
	var err error

	if from != "" {
    	startTime, err = time.Parse(time.RFC3339, from)
    	if err != nil {
        	return nil, fmt.Errorf("некорректная начальная дата")
    	}
	}

	if to != "" {
    	endTime, err = time.Parse(time.RFC3339, to)

    	if err != nil {
        	return nil, fmt.Errorf("некорректная конечная дата")
    	}
	}

	if from != "" && to != "" && startTime.After(endTime) {
    	return nil, fmt.Errorf("начальная дата больше конечной")
	}

    var pattern *regexp.Regexp

    if regex != "" {
        pattern, err = regexp.Compile(regex)
        if err != nil {
            return nil, fmt.Errorf("некорректное регулярное выражение")
        }
    }

    for _, event := range events {
        if agent != "" && event.Agent != agent {
            continue
        }
        if host != "" && event.Host != host {
            continue
        }
        if username != "" && event.Username != username {
            continue
        }
        if process != "" && event.Process != process {
            continue
        }
        if eventType != "" && event.EventType != eventType {
            continue
        }
        if severity != "" && event.Severity != severity {
            continue
        }
		if from != "" || to != "" {
    		eventTime, err := time.Parse(time.RFC3339, event.Timestamp)
    		if err != nil {
        		continue
    		}
    		if from != "" && eventTime.Before(startTime) {
        		continue
    		}
    		if to != "" && eventTime.After(endTime) {
        		continue
    		}
		}

        text := event.ID + " " + event.Agent + " " + event.Host + " " +
            event.Username + " " + event.Process + " " + event.EventType +
            " " + event.Severity + " " + event.Timestamp + " " + event.Message

        if search != "" && !strings.Contains(strings.ToLower(text), strings.ToLower(search)) {
            continue
        }
        if pattern != nil && !pattern.MatchString(text) {
            continue
        }
        result = append(result, event)
    }
    return result, nil
}

func paginateEvents(events []Event, c *gin.Context) (EventResponse, error) {
    var response EventResponse
    limit, err := strconv.Atoi(c.DefaultQuery("limit", "50"))

    if err != nil || limit < 1 || limit > 200 {
        return response, fmt.Errorf("limit должен быть от 1 до 200")
    }
    offset, err := strconv.Atoi(c.DefaultQuery("offset", "0"))

    if err != nil || offset < 0 {
        return response, fmt.Errorf("offset должен быть неотрицательным")
    }
    total := len(events)
    start := offset

    if start > total {
        start = total
    }
    end := start + limit

    if end > total {
        end = total
    }
    response.Items = events[start:end]

    response.Pagination.Limit = limit
    response.Pagination.Offset = offset
    response.Pagination.Total = total
    response.Pagination.HasMore = end < total

    return response, nil
}