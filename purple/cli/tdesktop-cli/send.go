package main

import (
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"path/filepath"
	"strings"
	"time"
	"unicode/utf8"
)

const sendUsage = "       tdesktop-cli send [--account N] [-f FILE]... [--album|--no-album] [--force-document] [--parse-mode md|html|none|rich] [--max-parts N] [--silent] [--print-ids] [--timeout DUR] [--] <receiver> [<message>|-]"
const sendLineLimit = 1024 * 1024

func parseSendOptions(o options, args []string, input io.Reader) (options, error) {
	send := flag.NewFlagSet("send", flag.ContinueOnError)
	send.SetOutput(io.Discard)
	send.StringVar(&o.socket, "socket", o.socket, "")
	send.BoolVar(&o.asJSON, "json", o.asJSON, "")
	account := send.Int("account", -1, "")
	parseMode := send.String("parse-mode", "md", "")
	maxParts := send.Int("max-parts", 3, "")
	album := send.Bool("album", true, "")
	noAlbum := send.Bool("no-album", false, "")
	forceDocument := send.Bool("force-document", false, "")
	silent := send.Bool("silent", false, "")
	send.BoolVar(&o.printIDs, "print-ids", false, "")
	send.DurationVar(&o.sendTimeout, "timeout", 10*time.Minute, "")
	var files []string
	addFile := func(value string) error {
		if value == "" {
			return errors.New("expected a file path")
		}
		path, err := filepath.Abs(value)
		if err != nil {
			return err
		}
		if len(files) == 64 {
			return errors.New("send accepts up to 64 attachments")
		}
		files = append(files, path)
		return nil
	}
	send.Func("file", "", addFile)
	send.Func("f", "", addFile)
	if err := send.Parse(args); err != nil {
		return o, err
	}
	if send.NArg() < 1 || send.NArg() > 2 || send.Arg(0) == "" {
		return o, errors.New(sendUsage)
	}
	switch strings.ToLower(*parseMode) {
	case "md", "markdown":
		*parseMode = "md"
	case "html", "none", "rich":
		*parseMode = strings.ToLower(*parseMode)
	default:
		return o, errors.New("--parse-mode must be md, html, none or rich")
	}
	if *maxParts < 0 || uint64(*maxParts) > 2147483647 {
		return o, errors.New("--max-parts must be between 0 and 2147483647")
	}
	if o.sendTimeout < time.Second || o.sendTimeout > 24*time.Hour {
		return o, errors.New("--timeout must be between 1s and 24h")
	}
	var invalidAccount, emptySocket, albumSpecified, noAlbumSpecified bool
	send.Visit(func(f *flag.Flag) {
		switch f.Name {
		case "account":
			invalidAccount = *account < 0 || uint64(*account) > 2147483647
			o.args["account"] = *account
		case "socket":
			emptySocket = o.socket == ""
		case "album":
			albumSpecified = true
		case "no-album":
			noAlbumSpecified = true
		}
	})
	if emptySocket {
		return o, errors.New("--socket needs a path")
	}
	if albumSpecified && noAlbumSpecified {
		return o, errors.New("choose --album or --no-album")
	}
	if invalidAccount {
		return o, errors.New("--account must be a nonnegative account index")
	}
	message := send.Arg(1)
	if message == "-" {
		body, err := io.ReadAll(io.LimitReader(input, sendLineLimit+1))
		if err != nil {
			return o, fmt.Errorf("reading message from stdin: %w", err)
		}
		if len(body) > sendLineLimit {
			return o, errors.New("stdin exceeds the 1 MiB socket limit")
		}
		message = string(body)
	}
	if !utf8.ValidString(message) {
		return o, errors.New("message must be UTF-8")
	}
	if strings.TrimSpace(message) == "" && len(files) == 0 {
		return o, errors.New("send needs a message or at least one file")
	}
	o.command = "message.send"
	o.args["destination"] = send.Arg(0)
	o.args["text"] = message
	o.args["parse_mode"] = *parseMode
	o.args["max_parts"] = *maxParts
	o.args["album"] = *album && !*noAlbum
	o.args["force_document"] = *forceDocument
	o.args["silent"] = *silent
	o.args["timeout_ms"] = o.sendTimeout.Milliseconds()
	if len(files) != 0 {
		o.args["files"] = files
	}
	return o, nil
}

func sendResult(result json.RawMessage, printIDs bool) (string, error) {
	var value struct {
		IDs []int32 `json:"ids"`
	}
	if err := json.Unmarshal(result, &value); err != nil || len(value.IDs) == 0 {
		return "", errors.New("invalid send result")
	}
	return formatSendIDs(value.IDs, printIDs)
}

func formatSendIDs(ids []int32, printIDs bool) (string, error) {
	var output strings.Builder
	for _, id := range ids {
		if id <= 0 {
			return "", errors.New("invalid sent message id")
		}
		if printIDs {
			fmt.Fprintln(&output, id)
		}
	}
	return output.String(), nil
}
