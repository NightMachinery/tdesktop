#include "purple/purple_settings_tree.h"

#include <QtGui/QInputMethodEvent>
#include <QtGui/QTextCursor>
#include <QtGui/QTextDocument>

#include <iostream>
#include <tuple>

namespace {

using namespace Purple;
using namespace Purple::SettingsTree;

int Checks = 0;
int Failures = 0;

void Check(bool test, const char *label) {
	++Checks;
	if (!test) {
		++Failures;
		std::cerr << "FAIL " << label << '\n';
	}
}

} // namespace

int main() {
	const auto global = QByteArray("[peek]\nready_timeout_seconds = 600\n"
		"[last_seen]\nreasons_p = true\n[lists.\"a.b\"]\ntitle = 'Fixtures'\n"
		"[playback]\nseek_step = '10s'\nfloating_round_size_mobile = '90%'\n"
		"[unknown]\nreserved = 'SECRET_TOKEN'\n");
	const auto own = QByteArray("[peek]\nready_timeout_seconds = 900\n[media_reply]\ntext = 'SECRET_REPLY'\n");
	const auto layers = LayerSettings(QString::fromUtf8(global), QStringLiteral("global.toml"),
		QString::fromUtf8(own), QStringLiteral("own.toml"), { .traceReads = true });
	const auto rows = Build(layers, {
		{ QStringLiteral("Studio"), QStringLiteral("global.toml"), global, true },
		{ QStringLiteral("Personal"), QStringLiteral("own.toml"), own, true },
	});
	const auto peek = Address({ QStringLiteral("peek"), QStringLiteral("ready_timeout_seconds") });
	const auto last = Address({ QStringLiteral("last_seen"), QStringLiteral("reasons_p") });
	const auto found = [&](const QString &path) {
		return std::find_if(rows.begin(), rows.end(), [&](const Row &row) { return row.key == path; });
	};
	const auto timeout = found(peek);
	Check(timeout != rows.end(), "builds a stable scalar address");
	if (timeout != rows.end()) {
		Check(timeout->effective.toInt() == 600, "uses actual effective value");
		Check(timeout->source == QStringLiteral("Explicit · default value · Studio"), "explicit default is pinned");
		Check(timeout->physical.size() == 2 && timeout->physical[1].inactive, "inactive own source is shown");
		Check(timeout->destination == QStringLiteral("Studio"), "app-wide edits name the actual source");
	}
	const auto reasons = found(last);
	Check(reasons != rows.end() && reasons->source == QStringLiteral("Inherited · same value · Studio"),
		"inherited default has a distinct source label");
	for (const auto &[key, value, label] : {
			std::tuple{ "days", 90, "History retention (days)" },
			{ "total_mib", 512, "Ordinary archive allowance (MiB)" },
			{ "timed_media_mib", 256, "Timed media allowance (MiB)" },
			{ "ordinary_file_mib", 16, "Ordinary file limit (MiB)" },
	}) {
		const auto row = found(QStringLiteral("archive.") + QString::fromLatin1(key));
		Check(row != rows.end() && row->editable && row->scope == SettingScope::AppWide
			&& row->effective.toInt() == value && row->label == QString::fromLatin1(label),
			"Customizable archive defaults are available before an archive table exists");
	}
	const auto pulseGroup = found(QStringLiteral("time_pulse"));
	Check(pulseGroup != rows.end() && pulseGroup->branch, "Time pulse has a group with no explicit config");
	const auto pulseStrength = found(QStringLiteral("time_pulse.levels.gentle.strength"));
	Check(pulseStrength != rows.end() && pulseStrength->editable
		&& pulseStrength->scope == SettingScope::AppWide && pulseStrength->effective.toDouble() == .32
		&& pulseStrength->defaultValue == QStringLiteral("0.32"),
		"all three level tables expose their actual built-in values");
	const auto &strength = DescribeSetting(SettingId::TimePulseStrength);
	Check(Decode(strength, QStringLiteral("0.65")) == SettingScalar(.65), "strength stages a double");
	Check(!Decode(strength, QStringLiteral("1.01")) && !Decode(strength, QStringLiteral("nan")),
		"strength refuses nonfinite and out-of-range values");
	Check(Decode(DescribeSetting(SettingId::TimePulseColor), QStringLiteral("#ABCDEF"))
		== SettingScalar(QStringLiteral("#ABCDEF")), "pulse color accepts RGB hex");
	Check(!Decode(DescribeSetting(SettingId::TimePulseColor), QStringLiteral("amber")),
		"pulse color refuses names");
	const auto &pulseInterval = DescribeSetting(SettingId::TimePulseInterval);
	Check(Decode(pulseInterval, QStringLiteral("1m")) == SettingScalar(QStringLiteral("60s"))
		&& !Decode(pulseInterval, QStringLiteral("off")), "pulse duration is positive");
	const auto desktopFloat = found(QStringLiteral("playback.floating_round_size"));
	const auto mobileFloat = found(QStringLiteral("playback.floating_round_size_mobile"));
	Check(desktopFloat != rows.end() && desktopFloat->editable
		&& desktopFloat->scope == SettingScope::AppWide
		&& desktopFloat->effective.toString() == QStringLiteral("chat"),
		"Customize exposes the Desktop size independently of the explicit mobile size");
	Check(mobileFloat != rows.end() && mobileFloat->editable
		&& mobileFloat->effective.toString() == QStringLiteral("90%"),
		"Customize preserves the separate mobile setting");
	const auto desktopFloatAddress = SettingAddress{
		QStringLiteral("playback"), QStringLiteral("floating_round_size"),
	};
	const auto globalRevision = MapSettingsSource(global).revision;
	const auto desktopPixels = EditSettingScalar(global, globalRevision,
		desktopFloatAddress, SettingScalar(QStringLiteral("200px")));
	const auto desktopPercent = EditSettingScalar(global, globalRevision,
		desktopFloatAddress, SettingScalar(QStringLiteral("90%")));
	Check(desktopPixels.status == SettingsEditStatus::Changed
		&& desktopPercent.status == SettingsEditStatus::InvalidValue
		&& desktopPercent.bytes == global,
		"Desktop edits accept pixels and reject mobile percentages");
	const auto archiveGlobal = QByteArray(
		"[archive]\ntimed_download = 'on_open'\n[archive.timed_download_by_class]\nbot = 'off'\n"
		"[archive.chats.\"user:17\"]\ntimed_download = 'on_open'\n");
	const auto archiveOwn = QByteArray("[archive.chats.\"user:17\"]\nordinary_on_arrival = true\n");
	const auto archive = LayerSettings(QString::fromUtf8(archiveGlobal), QStringLiteral("global.toml"),
		QString::fromUtf8(archiveOwn), QStringLiteral("own.toml"), { .traceReads = true });
	const auto archiveRows = Build(archive, {
		{ QStringLiteral("Global"), QStringLiteral("global.toml"), archiveGlobal, true },
		{ QStringLiteral("Account"), QStringLiteral("own.toml"), archiveOwn, true },
	}, [](const QString &) { return ArchiveV2::ChatClass::Bot; });
	const auto timed = std::find_if(archiveRows.begin(), archiveRows.end(), [](const Row &row) {
		return row.descriptor && row.descriptor->id == SettingId::ArchiveTimedDownload && row.address.size() == 4;
	});
	Check(timed != archiveRows.end() && timed->effective.toString() == QStringLiteral("off")
		&& timed->source == QStringLiteral("Inherited · Chat class"), "chat inherits its class in the preview");
	Check(timed != archiveRows.end() && timed->physical.size() == 1 && timed->physical.front().inactive
		&& timed->destination == QStringLiteral("Account"), "other account chat policy cannot leak into the preview");
	for (const auto id : { SettingId::ArchiveTimedDownload, SettingId::ArchiveDirectTimed,
			SettingId::ArchiveBotTimed, SettingId::ArchiveGroupTimed, SettingId::ArchiveChannelTimed }) {
		const auto &descriptor = DescribeSetting(id);
		for (const auto value : { QStringLiteral("off"), QStringLiteral("on_open") }) {
			Check(Decode(descriptor, value) == SettingScalar(value), "Customize stages a supported timed policy");
		}
		Check(!Decode(descriptor, QStringLiteral("on_arrival")), "Customize enforces the receipt gate");
	}
	const auto reply = QByteArray("[media_reply]\ntext = \"staged line one\\nstaged line two\"\n");
	const auto preview = LayerSettings(QString::fromUtf8(reply), QStringLiteral("fixture.toml"),
		QString::fromUtf8(reply), QStringLiteral("fixture.toml"), { .traceReads = true });
	const auto previewRows = Build(preview, {
		{ QStringLiteral("Fixture"), QStringLiteral("fixture.toml"), reply, true },
	});
	const auto stagedReply = std::find_if(previewRows.begin(), previewRows.end(), [](const Row &row) {
		return row.descriptor && row.descriptor->id == SettingId::ReplyText;
	});
	Check(stagedReply != previewRows.end()
		&& stagedReply->effective.toString() == QStringLiteral("staged line one\nstaged line two")
		&& stagedReply->defaultValue == QStringLiteral("@TranscribeThisAI"),
		"a staged multiline override keeps the built-in default in the inspector");
	const auto view = View(rows, {}, QStringLiteral("timeout peek"));
	Check(view.matches == 1 && std::any_of(view.rows.begin(), view.rows.end(), [&](size_t id) {
		return rows[id].key == peek;
	}), "orderless search reveals matching leaf and its ancestors");
	const auto folded = View(rows, {}, {});
	Check(View(rows, {}, {}).rows == folded.rows && std::none_of(folded.rows.begin(), folded.rows.end(),
		[&](size_t id) { return rows[id].key == peek; }), "clear filter restores original folds");
	Check(View(rows, {}, QStringLiteral("SECRET")).matches == 0, "never indexes sensitive or unknown values");
	Check(View(rows, {}, QStringLiteral("zzz none")).rows.empty(), "zero matches returns no rows");
	Check(View(rows, {}, QStringLiteral("zzz none"), peek).rows.size() > 1, "draft can keep the selected anchor until movement");
	Check(TomlPath({ QStringLiteral("lists"), QStringLiteral("a.b"), size_t(0), QStringLiteral("title") })
		== QStringLiteral("lists.\"a.b\".title"), "clipboard path quotes keys and leaves ordinal out");
	Check(TomlPath({ QStringLiteral("key\n") }) == QStringLiteral("\"key\\u000a\""),
		"clipboard path escapes a trailing newline in a quoted key");
	Check(Address({ QStringLiteral("a"), size_t(9), QStringLiteral("b") })
		!= Address({ QStringLiteral("a"), QStringLiteral("9"), QStringLiteral("b") }), "ordinals and literal keys differ");

	const auto &seconds = DescribeSetting(SettingId::ReadyTimeout);
	Check(Decode(seconds, QStringLiteral("5m")) == SettingScalar(int64(300)), "friendly duration uses real integer seconds");
	Check(!Decode(seconds, QStringLiteral("1.5s")), "fractional seconds refuse");
	Check(!Decode(seconds, QStringLiteral("5s")), "ready timeout obeys the real minimum");
	Check(!Step(seconds, QVariant(10), -1), "decrement at the minimum stages nothing");
	Check(!Step(seconds, QVariant(INT_MAX), 1), "increment at the maximum stages nothing");
	const auto &detent = DescribeSetting(SettingId::SeekStep);
	Check(Step(detent, QVariant(10), 1) == SettingScalar(QStringLiteral("15s")), "next allowed duration");
	Check(!Decode(detent, QStringLiteral("11s")), "unsupported duration refuses");
	const auto &retention = DescribeSetting(SettingId::BinKeep);
	Check(Step(retention, QVariant(0), 1) == SettingScalar(QStringLiteral("3600s"))
		&& Step(retention, QVariant(3600), -1) == SettingScalar(QStringLiteral("off")),
		"duration stepping skips unsupported values between off and the minimum");
	const auto &nudge = DescribeSetting(SettingId::LongNudge);
	Check(StepDurationField(nudge, QStringLiteral("30m"), 1) == QStringLiteral("31m"),
		"minute units step one minute and keep their suffix");
	Check(StepDurationField(nudge, QStringLiteral("2h"), -1) == QStringLiteral("1h"),
		"hour units step one hour and keep their suffix");
	Check(StepDurationField(nudge, QStringLiteral("1m"), -1) == QStringLiteral("off")
		&& StepDurationField(nudge, QStringLiteral("off"), 1) == QStringLiteral("60s"),
		"stepping across the minimum can turn a duration off and back on");
	Check(!StepDurationField(nudge, QStringLiteral("2147483647s"), 1)
		&& !StepDurationField(nudge, QStringLiteral("0.5h"), 1), "invalid or overflowing steps refuse");
	Check(Decode(DescribeSetting(SettingId::ReplyText), QStringLiteral(" a \n "))
		== SettingScalar(QStringLiteral(" a \n ")), "preserves native multiline text");
	Check(!Decode(DescribeSetting(SettingId::ReplyText), QStringLiteral(" \n ")), "blank reply refuses");
	Check(!CanReset(DescribeSetting(SettingId::RuleFrom)), "required field cannot reset");
	const auto invalid = QByteArray("[screen_time]\nretention_days = -10\n");
	const auto invalidLayer = LayerSettings(QString::fromUtf8(invalid), QStringLiteral("bad.toml"),
		{}, {}, { .accountPresent = false, .traceReads = true });
	const auto badRows = Build(invalidLayer, {
		{ QStringLiteral("Fixture"), QStringLiteral("bad.toml"), invalid, true },
	});
	const auto badDays = std::find_if(badRows.begin(), badRows.end(), [](const Row &row) {
		return row.descriptor && row.descriptor->id == SettingId::RetentionDays;
	});
	Check(badDays != badRows.end() && badDays->invalid && badDays->effective.toInt() == 90,
		"invalid raw value stays visible alongside the reader fallback");
	const auto mismatch = QByteArray("[lists.Friends]\nmembers = [42]\n[presets.work]\n"
		"list_order = [{ list = 'friends', notify_p = false }] # keep\n");
	const auto mismatchLayers = LayerSettings(QString::fromUtf8(mismatch), QStringLiteral("work.toml"),
		{}, {}, { .accountPresent = false, .traceReads = true });
	const auto mismatchRows = Build(mismatchLayers, {
		{ QStringLiteral("Fixture"), QStringLiteral("work.toml"), mismatch, true },
	});
	const auto fix = std::find_if(mismatchRows.begin(), mismatchRows.end(), [](const Row &row) {
		return row.listCaseFix.has_value();
	});
	Check(fix != mismatchRows.end() && fix->editable && fix->help.contains(QStringLiteral("'Friends'")),
		"case warning offers a correction with the existing list's spelling");
	if (fix != mismatchRows.end()) {
		const auto candidate = EditSettingScalar(mismatch, MapSettingsSource(mismatch).revision,
			fix->address, SettingScalar(*fix->listCaseFix));
		Check(candidate.ok() && candidate.bytes.contains("list = 'Friends', notify_p = false }] # keep"),
			"correction changes only the reference token");
	}
	const auto readOnlyRows = Build(mismatchLayers, {
		{ QStringLiteral("Fixture"), QStringLiteral("work.toml"), mismatch, false },
	});
	Check(std::none_of(readOnlyRows.begin(), readOnlyRows.end(), [](const Row &row) {
		return row.listCaseFix.has_value();
	}), "a read-only source still warns but cannot stage a correction");
	Check(ShouldHandleEditorKey(false, true, true, false) == EditorKey::Stage, "plain Return stages single line");
	const auto composition = QInputMethodEvent(QStringLiteral("仮"), {});
	const auto preedit = !composition.preeditString().isEmpty();
	Check(ShouldHandleEditorKey(preedit, true, true, false) == EditorKey::Native, "preedit owns Return");
	Check(ShouldHandleEditorKey(preedit, false, true, true) == EditorKey::Native, "preedit owns Escape");
	Check(ShouldHandleEditorKey(false, true, false, false) == EditorKey::Native, "multiline Return stays native");
	Check(ShouldHandleEditorKey(false, false, true, false) == EditorKey::Native, "native text undo stays native");
	auto document = QTextDocument();
	document.setPlainText(QStringLiteral("Existing reply"));
	auto caret = QTextCursor(&document);
	caret.movePosition(QTextCursor::End);
	caret.insertText(QStringLiteral("\nTemporary edit"));
	Check(document.isUndoAvailable(), "Qt records native multiline input for undo");
	document.undo();
	Check(document.toPlainText() == QStringLiteral("Existing reply"), "native document undo leaves staged settings alone");

	const auto color = ParseFixtureColor(QStringLiteral("#365A90"));
	Check(color == Rgb{ 54, 90, 144 }, "fixture hex to RGB");
	Check(color && EditFixtureColor(*color, 0, -100) == Rgb{ 0, 90, 144 }, "fixture channel clamps at zero");
	Check(!ParseFixtureColor(QStringLiteral("#11223344")), "fixture RGB rejects alpha");
	Check(!ParseFixtureColor(QStringLiteral("#365A90\n")), "fixture RGB requires exactly six digits");
	Check(color && FixtureColorHex(*color) == QStringLiteral("#365A90"), "fixture RGB formats hex");
	std::cout << Checks << " checks, " << Failures << " failures\n";
	return Failures ? 1 : 0;
}
