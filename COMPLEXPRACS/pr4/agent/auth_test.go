package main

import "testing"

func TestAuth(t *testing.T) {
	cases := []struct{ line, kind string }{
		{"sshd[2]: Accepted publickey for ivan from 127.0.0.1 port 123", "login_success"},
		{"sshd[3]: Failed password for invalid user ivan from 127.0.0.1 port 123", "login_failed"},
		{"sudo[4]: ivan : TTY=pts/0 ; USER=root ; COMMAND=/usr/bin/id", "sudo_success"},
		{"sudo[4]: ivan : 3 incorrect password attempts ; USER=root ; COMMAND=/usr/bin/id", "sudo_failed"},
		{"login[1]: pam_unix(login:session): session opened for user ivan(uid=1000) by LOGIN", "login_success"},
		{"gdm-password[1]: pam_unix(gdm-password:auth): authentication failure; uid=0 user=ivan", "login_failed"},
	}
	for _, c := range cases {
		parseAuth(c.line)
		select {
		case e := <-events:
			if e.EventType != c.kind || e.Username != "ivan" {
				t.Fatal(e)
			}
		default:
			t.Fatal("Событие не распознано", c.kind)
		}
	}
}
