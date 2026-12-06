package main

import (
	"bytes"
	"encoding/json"
	"fmt"
	"net"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

func TestSendOptions(t *testing.T) {
	o, err := parseOptionsWithInput([]string{
		"--socket", "/tmp/send.sock", "send", "--account", "2",
		"-f", "name with spaces", "--file=/tmp/second",
		"--parse-mode=rich", "--no-album", "--force-document",
		"--max-parts=0", "--silent", "--print-ids", "--timeout=15m", "--", "-123", "-",
	}, strings.NewReader("# Test\n\n- [ ] Task\n"))
	if err != nil {
		t.Fatal(err)
	}
	first, _ := filepath.Abs("name with spaces")
	expected := map[string]any{
		"account": 2, "destination": "-123", "text": "# Test\n\n- [ ] Task\n",
		"parse_mode": "rich", "files": []string{first, "/tmp/second"},
		"album": false, "force_document": true, "max_parts": 0, "silent": true,
		"timeout_ms": 900000,
	}
	got, _ := json.Marshal(o.args)
	want, _ := json.Marshal(expected)
	if string(got) != string(want) || o.command != "message.send" || !o.printIDs ||
		o.sendTimeout != 15*time.Minute || o.socket != "/tmp/send.sock" {
		t.Fatalf("options %#v; JSON %s; expected %s", o, got, want)
	}
}

func TestSendDefaults(t *testing.T) {
	o, err := parseOptions([]string{"send", "--json", "-f", "/tmp/input", "saved"})
	if err != nil || !o.asJSON || o.args["text"] != "" || o.args["max_parts"] != 3 ||
		o.args["album"] != true || o.args["parse_mode"] != "md" || o.sendTimeout != 10*time.Minute {
		t.Fatalf("defaults %#v, error %v", o, err)
	}
	for _, args := range [][]string{
		{"send", "me"},
		{"send", "--album", "--no-album", "me", "hello"},
		{"send", "--parse-mode=x", "me", "hello"},
		{"send", "--account=-1", "me", "hello"},
		{"send", "--max-parts=-1", "me", "hello"},
		{"send", "--timeout=0s", "me", "hello"},
		{"send", "--timeout=25h", "me", "hello"},
		{"send", "--socket=", "me", "hello"},
		{"send", "--file=", "me", "hello"},
		{"send", "me", "-", "extra"},
		{"send", "me", "\xff"},
	} {
		if _, err := parseOptions(args); err == nil {
			t.Errorf("%q unexpectedly accepted", args)
		}
	}
}

func TestSendResult(t *testing.T) {
	value := json.RawMessage(`{"ids":[123,456,789]}`)
	if got, err := sendResult(value, true); err != nil || got != "123\n456\n789\n" {
		t.Fatalf("got %q, err %v", got, err)
	}
	if got, err := sendResult(value, false); err != nil || got != "" {
		t.Fatalf("quiet send got %q, err %v", got, err)
	}
	for _, invalid := range []string{`{"ids":[]}`, `{"ids":[0]}`, `{"ids":[-3]}`, `{"ids":[3.5]}`} {
		if _, err := sendResult(json.RawMessage(invalid), true); err == nil {
			t.Errorf("accepted invalid receipt %s", invalid)
		}
	}
}

func TestSendFakeServer(t *testing.T) {
	for _, test := range []struct {
		json  bool
		reply string
		exit  int
		want  string
	}{
		{false, `{"ok":true,"result":{"ids":[12,13]}}`, 0, "12\n13\n"},
		{false, `{"ok":false,"error":{"code":"send-failed","message":"refused","ids":[12]}}`, 1, "12\n"},
		{false, `{"ok":false,"error":{"code":"locked","message":"refused"}}`, 2, ""},
		{true, `{"ok":true,"result":{"ids":[12,13]}}`, 0, ""},
	} {
		frame := `{"v":1,"id":1,` + test.reply[1:]
		path := fakeServer(t, func(conn net.Conn, request map[string]any) {
			args := request["args"].(map[string]any)
			if request["cmd"] != "message.send" || args["destination"] != "me" ||
				args["text"] != "hello" || args["parse_mode"] != "md" ||
				args["timeout_ms"] != json.Number("30000") {
				t.Errorf("unexpected send request: %v", request)
			}
			fmt.Fprintln(conn, frame)
		})
		args := []string{"--socket", path, "send", "--timeout", "30s", "--print-ids"}
		want := test.want
		if test.json {
			args = append(args, "--json")
			want = frame + "\n"
		}
		args = append(args, "me", "hello")
		var out, diagnostics bytes.Buffer
		if code := run(args, func(string) string { return "" }, "/unused", &out, &diagnostics); code != test.exit || out.String() != want {
			t.Errorf("output %q, exit %d (want %q, %d), diagnostics %s", out.String(), code, want, test.exit, diagnostics.String())
		}
	}
}
