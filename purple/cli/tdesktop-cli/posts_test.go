package main

import (
	"bufio"
	"bytes"
	"encoding/json"
	"fmt"
	"net"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"testing"
	"time"
)

type postsServer struct {
	path     string
	mutex    sync.Mutex
	requests []map[string]any
}

// Serves one connection per reply, in order, and records each request.
func newPostsServer(t *testing.T, replies ...string) *postsServer {
	t.Helper()
	dir, err := os.MkdirTemp("", "pp-")
	if err != nil {
		t.Fatal(err)
	}
	server := &postsServer{path: filepath.Join(dir, "s")}
	listener, err := net.Listen("unix", server.path)
	if err != nil {
		t.Fatal(err)
	}
	done := make(chan struct{})
	go func() {
		defer close(done)
		for _, reply := range replies {
			conn, err := listener.Accept()
			if err != nil {
				return
			}
			conn.SetDeadline(time.Now().Add(3 * time.Second))
			var request map[string]any
			if err := json.NewDecoder(bufio.NewReader(conn)).Decode(&request); err != nil {
				t.Errorf("request: %v", err)
			}
			server.mutex.Lock()
			server.requests = append(server.requests, request)
			server.mutex.Unlock()
			fmt.Fprintln(conn, `{"v":1,"id":1,`+reply[1:])
			conn.Close()
		}
	}()
	t.Cleanup(func() {
		listener.Close()
		<-done
		os.RemoveAll(dir)
	})
	return server
}

func (s *postsServer) seen() []map[string]any {
	s.mutex.Lock()
	defer s.mutex.Unlock()
	return append([]map[string]any(nil), s.requests...)
}

func runPostsTest(t *testing.T, server *postsServer, home string, args ...string) (int, string, string) {
	t.Helper()
	var out, diagnostics bytes.Buffer
	code := run(append([]string{"--socket", server.path, "posts"}, args...), func(string) string { return "" }, home, &out, &diagnostics)
	return code, out.String(), diagnostics.String()
}

func backupLines(t *testing.T, home string) []string {
	t.Helper()
	data, err := os.ReadFile(postsBackupFile(func(string) string { return "" }, home))
	if os.IsNotExist(err) {
		return nil
	}
	if err != nil {
		t.Fatal(err)
	}
	return strings.Split(strings.TrimSpace(string(data)), "\n")
}

func TestPostsOptions(t *testing.T) {
	o, err := parseOptionsWithInput([]string{"posts", "edit", "--account", "1", "--timeout=30s", "--", "-1000000000123", "7", "-"}, strings.NewReader("**new**\n"))
	if err != nil {
		t.Fatal(err)
	}
	got, _ := json.Marshal(o.args)
	want := `{"account":1,"chat":"-1000000000123","ids":[7],"parse_mode":"md","text":"**new**\n","timeout_ms":30000}`
	if string(got) != want || o.command != "posts.edit" {
		t.Fatalf("got %s for %s, want %s", got, o.command, want)
	}
	o, err = parseOptions([]string{"posts", "list", "--all", "--search", "milk", "@todo"})
	if err != nil || o.args["limit"] != postsPage || o.args["search"] != "milk" || !o.allPosts {
		t.Fatalf("list options %#v, error %v", o, err)
	}
	for _, args := range [][]string{
		{"posts"}, {"posts", "purge", "me"}, {"posts", "list"}, {"posts", "chats", "me"},
		{"posts", "list", "me", "extra"}, {"posts", "list", "--limit=0", "me"}, {"posts", "list", "--limit=101", "me"},
		{"posts", "list", "--before=-1", "me"}, {"posts", "list", "--all", "--json", "me"},
		{"posts", "get", "me"}, {"posts", "get", "me", "0"}, {"posts", "get", "me", "07"}, {"posts", "get", "me", "5", "5"},
		{"posts", "edit", "me", "5"}, {"posts", "edit", "me", "5", " "}, {"posts", "edit", "--parse-mode=rich", "me", "5", "x"},
		{"posts", "delete", "me"}, {"posts", "delete", "--account=-1", "me", "5"}, {"posts", "delete", "--timeout=0s", "me", "5"},
		{"posts", "get", "--with-media", "me", "5"},
	} {
		if _, err := parseOptions(args); err == nil {
			t.Errorf("%q unexpectedly accepted", args)
		}
	}
}

func TestPostsListPages(t *testing.T) {
	server := newPostsServer(t,
		`{"ok":true,"result":{"posts":[{"id":9},{"id":8}],"next_before":8}}`,
		`{"ok":false,"error":{"code":"flood-wait","message":"Telegram asks to wait 0 seconds."}}`,
		`{"ok":true,"result":{"posts":[{"id":3}],"next_before":3}}`,
		`{"ok":true,"result":{"posts":[]}}`)
	code, out, diagnostics := runPostsTest(t, server, t.TempDir(), "list", "--all", "@todo")
	if code != 0 || out != "{\"id\":9}\n{\"id\":8}\n{\"id\":3}\n" {
		t.Fatalf("exit %d, output %q, diagnostics %q", code, out, diagnostics)
	}
	var before []any
	for _, request := range server.seen() {
		before = append(before, request["args"].(map[string]any)["before"])
	}
	if fmt.Sprint(before) != "[<nil> 8 8 3]" {
		t.Fatalf("page cursors %v", before)
	}
}

func TestPostsListStopsOnStuckCursor(t *testing.T) {
	server := newPostsServer(t,
		`{"ok":true,"result":{"posts":[{"id":9}],"next_before":9}}`,
		`{"ok":true,"result":{"posts":[{"id":9}],"next_before":9}}`)
	if code, _, _ := runPostsTest(t, server, t.TempDir(), "list", "--all", "@todo"); code != 1 {
		t.Fatalf("exit %d for a page that does not advance", code)
	}
}

func TestPostsDeleteSavesFirst(t *testing.T) {
	home := t.TempDir()
	server := newPostsServer(t,
		`{"ok":true,"result":{"posts":[{"id":5,"text":"milk"}],"missing":[],"remaining":[6,7]}}`,
		`{"ok":true,"result":{"posts":[{"id":6,"text":"<b>"}],"missing":[7],"remaining":[]}}`,
		`{"ok":true,"result":{"deleted":[5,6],"missing":[7]}}`)
	code, out, diagnostics := runPostsTest(t, server, home, "delete", "@todo", "5", "6", "7")
	if code != 0 || out != "deleted 5 6\n" || !strings.Contains(diagnostics, "Not found: 7") {
		t.Fatalf("exit %d, output %q, diagnostics %q", code, out, diagnostics)
	}
	requests := server.seen()
	if len(requests) != 3 || requests[0]["cmd"] != "posts.get" || requests[1]["cmd"] != "posts.get" || requests[2]["cmd"] != "posts.delete" {
		t.Fatalf("requests %v", requests)
	}
	lines := backupLines(t, home)
	if len(lines) != 2 || !strings.Contains(lines[0], `"post":{"id":5,"text":"milk"}`) || !strings.Contains(lines[1], `"text":"<b>"`) {
		t.Fatalf("backup %q", lines)
	}
	info, err := os.Stat(postsBackupFile(func(string) string { return "" }, home))
	if err != nil || info.Mode().Perm() != 0o600 {
		t.Fatalf("backup mode %v, error %v", info, err)
	}
}

func TestPostsChangeStopsWithoutBackup(t *testing.T) {
	for name, reply := range map[string]string{
		"refused":   `{"ok":false,"error":{"code":"read-only","message":"refused"}}`,
		"absent":    `{"ok":true,"result":{"posts":[],"missing":[5],"remaining":[]}}`,
		"shortened": `{"ok":true,"result":{"posts":[{"id":5,"shortened":true}],"missing":[],"remaining":[]}}`,
		"lost":      `{"ok":true,"result":{"posts":[],"missing":[],"remaining":[]}}`,
		"stuck":     `{"ok":true,"result":{"posts":[],"missing":[],"remaining":[5]}}`,
	} {
		home := t.TempDir()
		server := newPostsServer(t, reply)
		code, _, _ := runPostsTest(t, server, home, "edit", "@todo", "5", "new")
		if want := map[bool]int{true: 2, false: 1}[name == "refused"]; code != want {
			t.Errorf("%s: exit %d, want %d", name, code, want)
		}
		if len(server.seen()) != 1 || backupLines(t, home) != nil {
			t.Errorf("%s: a change or a backup followed a failed read", name)
		}
	}
	home := t.TempDir()
	if err := os.WriteFile(filepath.Join(home, ".local"), nil, 0o600); err != nil {
		t.Fatal(err)
	}
	server := newPostsServer(t, `{"ok":true,"result":{"posts":[{"id":5}],"missing":[],"remaining":[]}}`)
	if code, _, _ := runPostsTest(t, server, home, "delete", "@todo", "5"); code != 1 || len(server.seen()) != 1 {
		t.Errorf("deleted without a saved copy: exit %d, %d requests", code, len(server.seen()))
	}
}

func TestPostsEditAndErrors(t *testing.T) {
	got := `{"ok":true,"result":{"posts":[{"id":5,"text":"old"}],"missing":[],"remaining":[]}}`
	for _, test := range []struct {
		reply string
		exit  int
		want  string
	}{
		{`{"ok":true,"result":{"id":5,"changed":true}}`, 0, "edited\n"},
		{`{"ok":true,"result":{"id":5,"changed":false}}`, 0, "unchanged\n"},
		{`{"ok":true,"result":{"id":5}}`, 1, ""},
		{`{"ok":false,"error":{"code":"denied","message":"refused"}}`, 2, ""},
		{`{"ok":false,"error":{"code":"cannot-edit","message":"refused"}}`, 1, ""},
	} {
		server := newPostsServer(t, got, test.reply)
		if code, out, _ := runPostsTest(t, server, t.TempDir(), "edit", "@todo", "5", "new"); code != test.exit || out != test.want {
			t.Errorf("%s: exit %d, output %q", test.reply, code, out)
		}
	}
	for code, exit := range map[string]int{"not-allowed": 2, "approval-needed": 2, "locked": 2, "not-found": 1} {
		server := newPostsServer(t, `{"ok":false,"error":{"code":"`+code+`","message":"refused"}}`)
		if got, _, _ := runPostsTest(t, server, t.TempDir(), "list", "@todo"); got != exit {
			t.Errorf("%s: exit %d, want %d", code, got, exit)
		}
	}
}

func TestPostsPhotos(t *testing.T) {
	dir := t.TempDir()
	from := filepath.Join(dir, "from.jpg")
	if err := os.WriteFile(from, []byte("jpeg"), 0o600); err != nil {
		t.Fatal(err)
	}
	server := newPostsServer(t,
		fmt.Sprintf(`{"ok":true,"result":{"path":%q}}`, from),
		`{"ok":false,"error":{"code":"no-photo","message":"This post has no photo."}}`)
	code, out, diagnostic := runPostsTest(t, server, dir, "photos", "--output", filepath.Join(dir, "out"), "@news", "7", "8")
	to := filepath.Join(dir, "out", "news-7.jpg")
	if body, err := os.ReadFile(to); err != nil || string(body) != "jpeg" || out != to+"\n" {
		t.Fatalf("out=%q err=%v", out, err)
	}
	if code == 0 || !strings.Contains(diagnostic, "Post 8: no-photo") {
		t.Fatalf("code=%d diagnostic=%q", code, diagnostic)
	}
	if _, err := os.Stat(from); !os.IsNotExist(err) {
		t.Fatal("the temporary file stays")
	}
	// A photo already there is not asked for again: the server has no reply left.
	if code, out, _ = runPostsTest(t, server, dir, "photos", "--output", filepath.Join(dir, "out"), "@news", "7"); code != 0 || out != to+"\n" {
		t.Fatalf("again: code=%d out=%q", code, out)
	}
}

func TestPostsChats(t *testing.T) {
	server := newPostsServer(t, `{"ok":true,"result":{"chats":[{"id":-1000000000123,"title":"Todo"}]}}`)
	if code, out, diagnostics := runPostsTest(t, server, t.TempDir(), "chats"); code != 0 || out != "{\"id\":-1000000000123,\"title\":\"Todo\"}\n" {
		t.Fatalf("exit %d, output %q, diagnostics %q", code, out, diagnostics)
	}
}

func TestPostsChatsEmpty(t *testing.T) {
	server := newPostsServer(t, `{"ok":true,"result":{"chats":[]}}`)
	code, out, diagnostics := runPostsTest(t, server, t.TempDir(), "chats")
	if code != 0 || out != "" || !strings.Contains(diagnostics, "Chats agents can use") {
		t.Fatalf("exit %d, output %q, diagnostics %q", code, out, diagnostics)
	}
}
