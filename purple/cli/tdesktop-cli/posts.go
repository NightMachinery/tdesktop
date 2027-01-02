package main

import (
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"
	"unicode/utf8"
)

const postsUsage = `       tdesktop-cli posts chats [--account N]
       tdesktop-cli posts list [--account N] [--limit N] [--before ID] [--search TEXT] [--all] [--] <chat>
       tdesktop-cli posts get [--account N] [--] <chat> <id>...
       tdesktop-cli posts photos [--account N] [--output DIR] [--] <chat> <id>...
       tdesktop-cli posts edit [--account N] [--parse-mode md|html|none] [--] <chat> <id> <text>|-
       tdesktop-cli posts delete [--account N] [--with-media] [--] <chat> <id>...`
const postsPage = 100
const waitNotice = 3 * time.Second

type postsReply struct {
	Posts      []json.RawMessage `json:"posts"`
	Missing    []int32           `json:"missing"`
	Remaining  []int32           `json:"remaining"`
	NextBefore int32             `json:"next_before"`
	Deleted    []int32           `json:"deleted"`
	Changed    *bool             `json:"changed"`
	Path       string            `json:"path"`
}

func parsePostsOptions(o options, args []string, input io.Reader) (options, error) {
	if len(args) == 0 {
		return o, errors.New(usage)
	}
	action := args[0]
	flags := flag.NewFlagSet("posts "+action, flag.ContinueOnError)
	flags.SetOutput(io.Discard)
	flags.StringVar(&o.socket, "socket", o.socket, "")
	flags.BoolVar(&o.asJSON, "json", o.asJSON, "")
	flags.DurationVar(&o.sendTimeout, "timeout", 10*time.Minute, "")
	account := flags.Int("account", -1, "")
	var limit, before int
	var search, parseMode string
	var withMedia bool
	switch action {
	case "chats", "get":
	case "list":
		flags.IntVar(&limit, "limit", 50, "")
		flags.IntVar(&before, "before", 0, "")
		flags.StringVar(&search, "search", "", "")
		flags.BoolVar(&o.allPosts, "all", false, "")
	case "edit":
		flags.StringVar(&parseMode, "parse-mode", "md", "")
	case "photos":
		flags.StringVar(&o.photoDir, "output", ".", "")
	case "delete":
		flags.BoolVar(&withMedia, "with-media", false, "")
	default:
		return o, fmt.Errorf("unknown posts action: %s", action)
	}
	if err := flags.Parse(args[1:]); err != nil {
		return o, err
	}
	if o.sendTimeout < time.Second || o.sendTimeout > 24*time.Hour {
		return o, errors.New("--timeout must be between 1s and 24h")
	}
	var invalidAccount bool
	flags.Visit(func(f *flag.Flag) {
		if f.Name == "account" {
			invalidAccount = *account < 0 || int64(*account) > 2147483647
			o.args["account"] = *account
		}
	})
	if invalidAccount {
		return o, errors.New("--account must be a nonnegative account index")
	}
	o.command = "posts." + action
	o.args["timeout_ms"] = o.sendTimeout.Milliseconds()
	if action == "chats" {
		if flags.NArg() != 0 {
			return o, errors.New("posts chats takes no arguments")
		}
		return o, nil
	}
	if flags.NArg() < 1 || flags.Arg(0) == "" {
		return o, errors.New(usage)
	}
	o.args["chat"] = flags.Arg(0)
	rest := flags.Args()[1:]
	switch action {
	case "list":
		if len(rest) != 0 {
			return o, errors.New("posts list takes one chat")
		}
		if limit < 1 || limit > postsPage {
			return o, errors.New("--limit must be between 1 and 100")
		}
		if before < 0 || int64(before) > 2147483647 {
			return o, errors.New("--before must be a post id")
		}
		if o.allPosts {
			if o.asJSON {
				return o, errors.New("--all prints one post per line; leave out --json")
			}
			limit = postsPage
		}
		o.args["limit"] = limit
		if before != 0 {
			o.args["before"] = before
		}
		if search != "" {
			o.args["search"] = search
		}
		return o, nil
	case "edit":
		if len(rest) != 2 {
			return o, errors.New("posts edit needs a chat, one post id and the new text")
		}
		if parseMode != "md" && parseMode != "html" && parseMode != "none" {
			return o, errors.New("--parse-mode must be md, html or none")
		}
		text := rest[1]
		if text == "-" {
			body, err := io.ReadAll(io.LimitReader(input, lineLimit+1))
			if err != nil {
				return o, fmt.Errorf("reading text from stdin: %w", err)
			}
			if len(body) > lineLimit {
				return o, errors.New("the new text is too long")
			}
			text = string(body)
		}
		if strings.TrimSpace(text) == "" || !utf8.ValidString(text) {
			return o, errors.New("the new text must be non-empty UTF-8")
		}
		o.args["text"] = text
		o.args["parse_mode"] = parseMode
		rest = rest[:1]
	case "delete":
		o.args["with_media"] = withMedia
	case "photos":
		if o.asJSON {
			return o, errors.New("posts photos prints file paths; leave out --json")
		}
	}
	ids, err := parsePostIDs(rest)
	if err != nil {
		return o, err
	}
	o.args["ids"] = ids
	return o, nil
}

func parsePostIDs(values []string) ([]int32, error) {
	if len(values) == 0 || len(values) > postsPage {
		return nil, errors.New("expected 1 to 100 post ids")
	}
	seen := map[int32]bool{}
	var ids []int32
	for _, value := range values {
		id, err := strconv.ParseInt(value, 10, 32)
		if err != nil || id < 1 || strconv.FormatInt(id, 10) != value {
			return nil, fmt.Errorf("invalid post id: %s", value)
		}
		if seen[int32(id)] {
			return nil, fmt.Errorf("repeated post id: %s", value)
		}
		seen[int32(id)] = true
		ids = append(ids, int32(id))
	}
	return ids, nil
}

type postsClient struct {
	ctx        context.Context
	path       string
	base       options
	diagnostic io.Writer
}

func (c *postsClient) call(command string, args map[string]any) ([]byte, postsReply, int, error) {
	o := c.base
	o.command = command
	o.args = map[string]any{"timeout_ms": c.base.args["timeout_ms"]}
	if account, ok := c.base.args["account"]; ok {
		o.args["account"] = account
	}
	for key, value := range args {
		o.args[key] = value
	}
	notice := time.AfterFunc(waitNotice, func() {
		fmt.Fprintln(c.diagnostic, "Still waiting. Purple may be asking the owner to approve this chat.")
	})
	line, reply, code, err := exchangeContext(c.ctx, c.path, o)
	notice.Stop()
	var value postsReply
	if err == nil {
		if err = json.Unmarshal(reply.Result, &value); err != nil {
			return line, value, 1, errors.New("invalid posts result")
		}
	}
	return line, value, code, err
}

// The copy is on disk before the post changes, so a crash cannot lose it.
func savePosts(file, action string, chat any, posts []json.RawMessage) error {
	if err := os.MkdirAll(filepath.Dir(file), 0o700); err != nil {
		return err
	}
	out, err := os.OpenFile(file, os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0o600)
	if err != nil {
		return err
	}
	defer out.Close()
	var lines bytes.Buffer
	encoder := json.NewEncoder(&lines)
	encoder.SetEscapeHTML(false)
	for _, post := range posts {
		if err := encoder.Encode(map[string]any{
			"saved": time.Now().UTC().Format(time.RFC3339), "action": action, "chat": chat, "post": post,
		}); err != nil {
			return err
		}
	}
	if _, err := out.Write(lines.Bytes()); err != nil {
		return err
	}
	return out.Sync()
}

func postsBackupFile(getenv func(string) string, home string) string {
	state := getenv("XDG_STATE_HOME")
	if !filepath.IsAbs(state) {
		state = filepath.Join(home, ".local", "state")
	}
	return filepath.Join(state, "tdesktop-cli", "posts-backup.jsonl")
}

func (c *postsClient) backup(file, action string) (int, error) {
	ids := c.base.args["ids"].([]int32)
	want := len(ids)
	var posts []json.RawMessage
	missing := 0
	for len(ids) != 0 {
		_, value, code, err := c.call("posts.get", map[string]any{"chat": c.base.args["chat"], "ids": ids})
		if err != nil {
			return code, err
		}
		posts = append(posts, value.Posts...)
		missing += len(value.Missing)
		if len(value.Remaining) >= len(ids) {
			return 1, errors.New("invalid posts result")
		}
		ids = value.Remaining
	}
	if len(posts)+missing != want {
		return 1, errors.New("could not read every post, so nothing was changed")
	}
	if len(posts) == 0 {
		return 1, errors.New("not-found: none of these posts exist in this chat")
	}
	for _, post := range posts {
		var value struct {
			ID        int32 `json:"id"`
			Shortened bool  `json:"shortened"`
		}
		if json.Unmarshal(post, &value) != nil || value.ID < 1 {
			return 1, errors.New("invalid post in the result")
		}
		if value.Shortened {
			return 1, fmt.Errorf("post %d is too long to save a full copy, so nothing was changed", value.ID)
		}
	}
	if err := savePosts(file, action, c.base.args["chat"], posts); err != nil {
		return 1, fmt.Errorf("could not save a copy, so nothing was changed: %w", err)
	}
	return 0, nil
}

func printPosts(out io.Writer, posts []json.RawMessage) {
	for _, post := range posts {
		fmt.Fprintln(out, string(post))
	}
}

func floodWait(err error) time.Duration {
	var seconds int
	if _, scan := fmt.Sscanf(err.Error(), "flood-wait: Telegram asks to wait %d seconds.", &seconds); scan != nil || seconds < 0 || seconds > 120 {
		return -1
	}
	return time.Duration(seconds+1) * time.Second
}

// Purple leaves each photo in the user's temporary folder; this moves it out.
func takePhoto(from, to string) error {
	defer os.Remove(from)
	in, err := os.Open(from)
	if err != nil {
		return err
	}
	defer in.Close()
	out, err := os.OpenFile(to, os.O_CREATE|os.O_EXCL|os.O_WRONLY, 0o600)
	if err != nil {
		return err
	}
	if _, err = io.Copy(out, in); err == nil {
		err = out.Close()
	} else {
		out.Close()
	}
	if err != nil {
		os.Remove(to)
	}
	return err
}

func (c *postsClient) photos(out io.Writer) (int, error) {
	dir, err := filepath.Abs(c.base.photoDir)
	if err != nil {
		return 1, err
	}
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return 1, err
	}
	name := strings.TrimLeft(c.base.args["chat"].(string), "@-")
	result := 0
	for _, id := range c.base.args["ids"].([]int32) {
		to := filepath.Join(dir, fmt.Sprintf("%s-%d.jpg", filepath.Base(name), id))
		if _, err := os.Stat(to); err == nil {
			fmt.Fprintln(out, to)
			continue
		}
		args := map[string]any{"chat": c.base.args["chat"], "ids": []int32{id}}
		_, value, code, err := c.call("posts.photo", args)
		if err != nil {
			if wait := floodWait(err); wait >= 0 {
				select {
				case <-time.After(wait):
				case <-c.ctx.Done():
					return 1, c.ctx.Err()
				}
				_, value, code, err = c.call("posts.photo", args)
			}
		}
		if err == nil && !filepath.IsAbs(value.Path) {
			code, err = 1, errors.New("invalid photo result")
		}
		if err == nil {
			code, err = 1, takePhoto(value.Path, to)
		}
		if err != nil && strings.HasPrefix(err.Error(), "no-photo") {
			fmt.Fprintf(c.diagnostic, "Post %d: %v\n", id, err)
			result = code
		} else if err != nil {
			return code, err
		} else {
			fmt.Fprintln(out, to)
		}
	}
	return result, nil
}

func (c *postsClient) listAll(out io.Writer) (int, error) {
	args := map[string]any{}
	for _, key := range []string{"chat", "limit", "before", "search"} {
		if value, ok := c.base.args[key]; ok {
			args[key] = value
		}
	}
	for {
		_, value, code, err := c.call("posts.list", args)
		if err != nil {
			if wait := floodWait(err); wait >= 0 {
				select {
				case <-time.After(wait):
					continue
				case <-c.ctx.Done():
					return 1, c.ctx.Err()
				}
			}
			if before, ok := args["before"]; ok {
				err = fmt.Errorf("%w (continue with --before %v)", err, before)
			}
			return code, err
		}
		printPosts(out, value.Posts)
		if value.NextBefore <= 1 {
			return 0, nil
		}
		if before, ok := args["before"].(int32); ok && value.NextBefore >= before {
			return 1, errors.New("invalid posts page")
		}
		args["before"] = value.NextBefore
	}
}

func runPosts(ctx context.Context, path string, o options, getenv func(string) string, home string, out, diagnostic io.Writer) int {
	client := &postsClient{ctx: ctx, path: path, base: o, diagnostic: diagnostic}
	fail := func(code int, err error) int {
		fmt.Fprintln(diagnostic, err)
		if strings.HasPrefix(err.Error(), "automation-disabled") {
			fmt.Fprintln(diagnostic, "Enable Local automation in Purple Settings and confirm both dialogs.")
		}
		return code
	}
	if o.allPosts {
		if code, err := client.listAll(out); err != nil {
			return fail(code, err)
		}
		return 0
	}
	if o.command == "posts.photos" {
		code, err := client.photos(out)
		if err != nil {
			return fail(code, err)
		}
		return code
	}
	if o.command == "posts.edit" || o.command == "posts.delete" {
		file := postsBackupFile(getenv, home)
		if code, err := client.backup(file, strings.TrimPrefix(o.command, "posts.")); err != nil {
			return fail(code, err)
		}
		fmt.Fprintln(diagnostic, "Saved a copy in "+file)
	}
	line, value, code, err := client.call(o.command, o.args)
	if o.asJSON && line != nil {
		fmt.Fprintln(out, string(line))
	}
	if err != nil {
		return fail(code, err)
	}
	if o.asJSON {
		return 0
	}
	switch o.command {
	case "posts.chats":
		var reply response
		var chats struct {
			Chats []json.RawMessage `json:"chats"`
		}
		if json.Unmarshal(line, &reply) != nil || json.Unmarshal(reply.Result, &chats) != nil {
			return fail(1, errors.New("invalid chats result"))
		}
		printPosts(out, chats.Chats)
		if len(chats.Chats) == 0 {
			fmt.Fprintln(diagnostic, "No chats are available now. The owner adds them in Purple Settings, Chats agents can use.")
		}
	case "posts.list", "posts.get":
		printPosts(out, value.Posts)
		if value.NextBefore > 1 {
			fmt.Fprintf(diagnostic, "Older posts: --before %d\n", value.NextBefore)
		}
		if len(value.Remaining) != 0 {
			fmt.Fprintf(diagnostic, "Did not fit, ask again: %s\n", joinIDs(value.Remaining))
		}
	case "posts.edit":
		if value.Changed == nil {
			return fail(1, errors.New("invalid edit result"))
		}
		if *value.Changed {
			fmt.Fprintln(out, "edited")
		} else {
			fmt.Fprintln(out, "unchanged")
		}
	case "posts.delete":
		if len(value.Deleted) == 0 {
			return fail(1, errors.New("invalid delete result"))
		}
		fmt.Fprintln(out, "deleted "+joinIDs(value.Deleted))
	}
	if len(value.Missing) != 0 {
		fmt.Fprintf(diagnostic, "Not found: %s\n", joinIDs(value.Missing))
	}
	return 0
}

func joinIDs(ids []int32) string {
	parts := make([]string, len(ids))
	for i, id := range ids {
		parts[i] = strconv.Itoa(int(id))
	}
	return strings.Join(parts, " ")
}
