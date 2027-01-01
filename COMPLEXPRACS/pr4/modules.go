package main

type Task struct {
	ID        string  `json:"id"`
	Type      string  `json:"type"`
	Payload   string  `json:"payload"`
	Priority  int     `json:"priority"`
	Status    string  `json:"status"`
	CreatedAt string  `json:"created_at"`
	UpdatedAt string  `json:"updated_at"`
	Error     *string `json:"error"`
}

type Pagination struct {
	Limit   int  `json:"limit"`
	Offset  int  `json:"offset"`
	Total   int  `json:"total"`
	HasMore bool `json:"has_more"`
}

type TaskResponse struct {
	Items      []Task     `json:"items"`
	Pagination Pagination `json:"pagination"`
}

type Event struct {
	ID        string `json:"id"`
	Agent     string `json:"agent"`
	Host      string `json:"host"`
	Username  string `json:"username"`
	Process   string `json:"process"`
	EventType string `json:"event_type"`
	Severity  string `json:"severity"`
	Timestamp string `json:"timestamp"`
	Message   string `json:"message"`
}

type Dashboard struct {
    Agents []AgentInfo `json:"agents"`
    Hosts map[string]int `json:"hosts"`
    EventTypes map[string]int `json:"event_types"`
    Severity map[string]int `json:"severity"`
    Users map[string]int `json:"users"`
    Processes map[string]int `json:"processes"`
    LastLogins []Event `json:"last_logins"`
    HourlyEvents []HourStats `json:"hourly_events"`
}

type HourStats struct {
    Hour string `json:"hour"`
    Count int `json:"count"`
}

type EventResponse struct {
    Items []Event `json:"items"`
    Pagination Pagination `json:"pagination"`
}