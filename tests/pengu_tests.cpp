// Tests that try to break Pengu's logic: double payouts, time travel, broken
// save files, impossible placements and the like.

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QtTest>

#include "account.h"
#include "catalog.h"
#include "game.h"
#include "habits.h"
#include "island.h"
#include "profile.h"
#include "qrcode.h"
#include "reminders.h"
#include "theme.h"
#include "translator.h"
#include "updater.h"

#include "fakeserver.h"

class PenguTests : public QObject {
    Q_OBJECT

    // Monday 2026-11-16 … Sunday 2026-11-22; "today" is Wednesday the 18th.
    // Plain members: moc cannot parse brace-initialized ones.
    const QDate monday = QDate(2026, 11, 16);
    const QDate today = QDate(2026, 11, 18);

    static QString iso(const QDate &d) { return d.toString(Qt::ISODate); }

    static void write(const QString &path, const QByteArray &contents) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(contents);
    }

private slots:
    // ------------------------------------------------------------- qr codes

    void qrModulesHaveFinderPatterns() {
        const QString link = "https://github.com/test/pengu/releases/latest#pengu-friend=0123456789abcdef0123456789abcdef";
        const QList<QBitArray> rows = QrCode::modules(link);
        const int size = rows.size();
        QVERIFY(size >= 21);
        QCOMPARE((size - 17) % 4, 0);
        for (const QBitArray &row : rows)
            QCOMPARE(row.size(), size);
        // The three finder squares: dark corners with a light ring inside.
        QVERIFY(rows[0][0] && rows[0][6] && rows[6][0] && rows[6][6]);
        QVERIFY(!rows[1][1]);
        QVERIFY(rows[0][size - 1] && rows[size - 1][0]);
        QVERIFY(!rows[1][size - 2] && !rows[size - 2][1]);
        QVERIFY(QrCode::modules(QString()).isEmpty());
    }

    // ---------------------------------------------------------------- profile

    void levelCurveMatchesTheOriginal() {
        // Monke's settings showed "Level 4 • 134 XP" and the stats "44/70".
        const auto info = Profile::levelFor(134);
        QCOMPARE(info.level, 4);
        QCOMPARE(info.into, 44);
        QCOMPARE(info.needed, 70);
        QCOMPARE(Profile::levelFor(0).level, 1);
        QCOMPARE(Profile::levelFor(9).level, 1);
        QCOMPARE(Profile::levelFor(10).level, 2);
        QCOMPARE(Profile::levelFor(-50).level, 1);
        // A corrupt save with an absurd number must not hang.
        QVERIFY(Profile::levelFor(INT_MAX).level <= 10000);
    }

    void spendingIsChecked() {
        Profile p;
        p.reward(30, 0);
        QVERIFY(!p.spend(31));
        QVERIFY(!p.spend(-5));
        QCOMPARE(p.fish(), 30);
        QVERIFY(p.spend(30));
        QCOMPARE(p.fish(), 0);
        p.reward(0, -100);
        QCOMPARE(p.xp(), 0);
    }

    void profileSurvivesGarbage() {
        Profile p;
        p.fromJson(QJsonObject{{"xp", -40}, {"penguinName", "   "}, {"weekStartsMonday", "yes"}});
        QCOMPARE(p.xp(), 0);
        QCOMPARE(p.penguinName(), QString("Pengu"));
        QVERIFY(p.weekStartsMonday()); // Wrong type falls back to the default.
        QVERIFY(!p.userId().isEmpty());
    }

    // ----------------------------------------------------------------- habits

    void invalidHabitsAreRejected() {
        Profile p;
        HabitBook book(&p);
        book.setToday(today);
        QVERIFY(book.add({{"name", ""}}).isEmpty());
        QVERIFY(book.add({{"name", "    "}}).isEmpty());
        QVERIFY(book.add({{"name", "Ok"}, {"reminderTime", "25:00"}}).isEmpty());
        const QString id = book.add({{"name", QString(300, 'x')}, {"difficulty", 99}, {"days", 0xFFFF}});
        QVERIFY(!id.isEmpty());
        const auto *h = book.find(id);
        QCOMPARE(h->name.size(), HabitBook::MaxNameLength);
        QCOMPARE(h->difficulty, 4);
        QCOMPARE(h->days, 0x7f);
        QVERIFY(!book.update(id, {{"name", " "}}));
        QCOMPARE(book.find(id)->name.size(), HabitBook::MaxNameLength); // Unchanged after a failed update.
        QVERIFY(!book.update("nope", {{"name", "x"}}));
    }

    void doneNeverPaysTwice() {
        Profile p;
        HabitBook book(&p);
        book.setToday(today);
        const QString id = book.add({{"name", "Swim"}, {"difficulty", 2}});
        QSignalSpy paid(&book, &HabitBook::paidOut);
        QVERIFY(book.setStatus(id, iso(today), "done"));
        QVERIFY(book.setStatus(id, iso(today), "done"));
        QCOMPARE(p.fish(), 10);
        QCOMPARE(p.xp(), 10);
        QCOMPARE(paid.size(), 1);
        QCOMPARE(paid.at(0).at(0).toInt(), 10);
        // Done -> skipped takes the payout back; skipped -> done pays once.
        QVERIFY(book.setStatus(id, iso(today), "skipped"));
        QCOMPARE(p.fish(), 0);
        QVERIFY(book.setStatus(id, iso(today), "done"));
        QCOMPARE(paid.size(), 2);
        QVERIFY(book.setStatus(id, iso(today), ""));
        QCOMPARE(p.fish(), 0);
        QCOMPARE(p.xp(), 0);
        QCOMPARE(paid.size(), 2); // Refunds are no payout.
    }

    void refundUsesWhatWasPaid() {
        // Raising the difficulty after ticking must not refund more than was paid.
        Profile p;
        HabitBook book(&p);
        book.setToday(today);
        const QString id = book.add({{"name", "Read"}, {"difficulty", 0}});
        book.setStatus(id, iso(today), "done");
        QCOMPARE(p.fish(), 2);
        book.update(id, {{"difficulty", 4}});
        book.setStatus(id, iso(today), "");
        QCOMPARE(p.fish(), 0);
    }

    void undoAfterSpendingGoesNegative() {
        Profile p;
        HabitBook book(&p);
        book.setToday(today);
        const QString id = book.add({{"name", "Run"}, {"difficulty", 3}});
        book.setStatus(id, iso(today), "done");
        QVERIFY(p.spend(20));
        book.setStatus(id, iso(today), "");
        QCOMPARE(p.fish(), -20); // No free sardines from tick, buy, untick.
    }

    void noTimeTravel() {
        Profile p;
        HabitBook book(&p);
        book.setToday(today);
        const QString id = book.add({{"name", "Walk"}});
        QVERIFY(!book.setStatus(id, iso(today.addDays(1)), "done"));
        QVERIFY(!book.setStatus(id, iso(today.addDays(-1)), "done")); // Before it existed.
        QVERIFY(!book.setStatus(id, "not-a-date", "done"));
        QVERIFY(!book.setStatus(id, iso(today), "finished"));
        QVERIFY(!book.setStatus("ghost", iso(today), "done"));
        QCOMPARE(p.fish(), 0);
        book.shiftDay(1);
        QCOMPARE(book.viewDate(), iso(today));
    }

    void backfillFromAPastDay() {
        Profile p;
        HabitBook book(&p);
        book.setToday(today);
        book.shiftDay(-2);
        const QString id = book.add({{"name", "Stretch"}});
        QCOMPARE(book.find(id)->created, today.addDays(-2));
        QVERIFY(book.setStatus(id, iso(today.addDays(-2)), "done"));
    }

    void scheduleAndSections() {
        Profile p;
        HabitBook book(&p);
        book.setToday(today); // Wednesday
        const QString wed = book.add({{"name", "A"}, {"days", 1 << 2}});
        const QString mon = book.add({{"name", "B"}, {"days", 1 << 0}});
        const QString grouped = book.add({{"name", "C"}, {"group", "Gym"}});
        const QVariantList sections = book.sections("todo");
        // Ungrouped, Gym, then not scheduled today.
        QCOMPARE(sections.size(), 3);
        QCOMPARE(sections.at(0).toMap().value("habits").toList().size(), 1);
        QCOMPARE(sections.at(1).toMap().value("title").toString(), QString("Gym"));
        QCOMPARE(sections.at(2).toMap().value("key").toString(), QString("unscheduled"));
        QCOMPARE(sections.at(2).toMap().value("habits").toList().first().toMap().value("id").toString(), mon);
        book.setStatus(wed, iso(today), "done");
        QCOMPARE(book.sections("done").first().toMap().value("habits").toList().size(), 1);
        QCOMPARE(book.sections("todo").at(0).toMap().value("habits").toList().size(), 0);
        QCOMPARE(book.progress().value("scheduled").toInt(), 2);
        QCOMPARE(book.progress().value("done").toInt(), 1);
        Q_UNUSED(grouped);
    }

    void groupsSortIgnoringCaseAndAccents() {
        Profile p;
        HabitBook book(&p);
        book.setToday(today);
        QVERIFY(book.sections("todo").isEmpty()); // The page shows its "no habits" hint.
        QCOMPARE(book.sections("done").size(), 1);
        for (const char *group : {"Übungen", "Zähne", "Morgens", "abends"})
            book.add({{"name", "x"}, {"group", QString::fromUtf8(group)}});
        // Sections and the Group picker agree, A–Z on every platform.
        const QStringList order{"abends", "Morgens", "Übungen", "Zähne"};
        QCOMPARE(book.groups(), order);
        QStringList titles;
        for (const auto &section : book.sections("todo"))
            titles << section.toMap().value("title").toString();
        QCOMPARE(titles, QStringList() << QString() << order << QString()); // Ungrouped, …, unscheduled.
    }

    void perfectDays() {
        Profile p;
        HabitBook book(&p);
        book.setToday(monday);
        const QString a = book.add({{"name", "A"}});
        const QString b = book.add({{"name", "B"}});
        book.setToday(monday.addDays(3)); // Thursday
        // Mon: both done. Tue: done + skipped. Wed: both skipped. Thu: open.
        for (const auto &id : {a, b})
            book.setStatus(id, iso(monday), "done");
        book.setStatus(a, iso(monday.addDays(1)), "done");
        book.setStatus(b, iso(monday.addDays(1)), "skipped");
        book.setStatus(a, iso(monday.addDays(2)), "skipped");
        book.setStatus(b, iso(monday.addDays(2)), "skipped");
        QCOMPARE(book.perfectDay(monday), 1);
        QCOMPARE(book.perfectDay(monday.addDays(1)), 1);
        QCOMPARE(book.perfectDay(monday.addDays(2)), 0); // Skipping everything is not perfect.
        QCOMPARE(book.longestPerfectStreak(), 2);
        QCOMPARE(book.currentPerfectStreak(), 0);
        // Fix Wednesday; today (Thursday) still open must not break the streak.
        book.setStatus(a, iso(monday.addDays(2)), "done");
        QCOMPARE(book.currentPerfectStreak(), 3);
        book.setStatus(a, iso(monday.addDays(3)), "done");
        book.setStatus(b, iso(monday.addDays(3)), "done");
        QCOMPARE(book.currentPerfectStreak(), 4);
        QCOMPARE(book.progress().value("streak").toInt(), 4);
    }

    void daysWithoutPlansAreNeutral() {
        Profile p;
        HabitBook book(&p);
        book.setToday(monday);
        const QString weekdays = book.add({{"name", "Work"}, {"days", 0x1f}}); // Mon–Fri
        book.setToday(monday.addDays(7));                                      // Next Monday
        for (int i = 0; i < 5; ++i)
            book.setStatus(weekdays, iso(monday.addDays(i)), "done");
        book.setStatus(weekdays, iso(monday.addDays(7)), "done");
        // The weekend in between had nothing planned and does not break it.
        QCOMPARE(book.currentPerfectStreak(), 6);
        QCOMPARE(book.perfectDay(monday.addDays(5)), -1);
    }

    void streakGraceAndStrict() {
        Profile p;
        HabitBook book(&p);
        book.setToday(monday);
        const QString id = book.add({{"name", "Daily"}});
        book.setToday(monday.addDays(6));
        // Done, done, missed, done, missed, missed, done(today)
        for (int day : {0, 1, 3, 6})
            book.setStatus(id, iso(monday.addDays(day)), "done");
        QCOMPARE(book.longestStreak(*book.find(id)), 3); // One missed day is forgiven.
        p.setStrictStreaks(true);
        QCOMPARE(book.longestStreak(*book.find(id)), 2);
        // A skip pauses instead of breaking, even when strict.
        book.setStatus(id, iso(monday.addDays(2)), "skipped");
        QCOMPARE(book.longestStreak(*book.find(id)), 3);
    }

    void deletingKeepsHistory() {
        Profile p;
        HabitBook book(&p);
        book.setToday(today);
        const QString id = book.add({{"name", "Old"}, {"difficulty", 1}});
        book.setStatus(id, iso(today), "done");
        QVERIFY(book.remove(id));
        QVERIFY(!book.remove(id));
        QCOMPARE(p.fish(), 5);
        QCOMPARE(book.stats().value("totalCompleted").toInt(), 1);
        QCOMPARE(book.sections("done").first().toMap().value("habits").toList().size(), 0);
    }

    void heatmapShape() {
        Profile p;
        HabitBook book(&p);
        book.setToday(today);
        const QVariantList cells = book.heatmap(4);
        QCOMPARE(cells.size(), 28);
        QCOMPARE(cells.first().toMap().value("date").toString(), iso(monday.addDays(-21)));
        QVERIFY(!cells.at(23).toMap().value("future").toBool()); // Wednesday is today.
        QVERIFY(cells.at(24).toMap().value("future").toBool());
        p.setWeekStartsMonday(false);
        QCOMPARE(book.heatmap(1).first().toMap().value("date").toString(), iso(QDate(2026, 11, 15)));
        QCOMPARE(book.heatmap(0).size(), 7);
        QCOMPARE(book.heatmap(100000).size(), 104 * 7);
    }

    void midnightMovesToday() {
        Profile p;
        HabitBook book(&p);
        book.setToday(today);
        QVERIFY(book.viewingToday());
        book.setToday(today.addDays(1));
        QCOMPARE(book.viewDate(), iso(today.addDays(1)));
        // Someone browsing an older day stays there.
        book.shiftDay(-3);
        book.setToday(today.addDays(2));
        QCOMPARE(book.viewDate(), iso(today.addDays(-2)));
    }

    void browsingDaysSavesNothing() {
        Profile p;
        HabitBook book(&p);
        book.setToday(today);
        const QString id = book.add({{"name", "Walk"}});
        QSignalSpy changed(&book, &HabitBook::changed);
        QSignalSpy edited(&book, &HabitBook::edited);
        book.shiftDay(-1);
        book.goToday();
        book.goToday(); // Already there: not even a refresh.
        QCOMPARE(changed.size(), 2);
        QCOMPARE(edited.size(), 0);
        book.setStatus(id, iso(today), "done");
        QCOMPARE(edited.size(), 1);
    }

    void ticksDatedAheadSurviveFlyingWest() {
        // Ticked in Tokyo, reopened in Los Angeles where it is still the day before.
        Profile p;
        HabitBook book(&p);
        book.setToday(today.addDays(-1));
        const QString id = book.add({{"name", "Run"}, {"difficulty", 3}});
        book.setToday(today);
        QVERIFY(book.setStatus(id, iso(today), "done"));

        Profile p2;
        HabitBook west(&p2);
        west.setToday(today.addDays(-1));
        west.fromJson(book.toJson());
        west.setToday(today);
        QCOMPARE(west.status(id, today), QString("done"));
        QVERIFY(west.setStatus(id, iso(today), "done"));
        QCOMPARE(p2.fish(), 0); // Not paid a second time.
    }

    void habitsRoundTripAndSanitize() {
        Profile p;
        HabitBook book(&p);
        book.setToday(today);
        const QString id = book.add({{"name", "Keep"}, {"group", "G"}, {"reminder", true}, {"reminderTime", "07:30"}});
        book.setStatus(id, iso(today), "done");
        const QJsonObject saved = book.toJson();

        Profile p2;
        HabitBook copy(&p2);
        copy.setToday(today);
        copy.fromJson(saved);
        QCOMPARE(copy.count(), 1);
        QCOMPARE(copy.find(id)->reminderTime, QString("07:30"));
        QCOMPARE(copy.status(id, today), QString("done"));
        QCOMPARE(p2.fish(), 0); // Loading never pays out again.

        // Duplicates, nameless habits, bad dates and bad statuses are dropped.
        QJsonObject broken = saved;
        QJsonArray list = broken.value("habits").toArray();
        list.append(list.first());
        list.append(QJsonObject{{"id", "x"}, {"name", ""}});
        list.append(QJsonObject{{"id", "y"}, {"name", "Bad time"}, {"reminderTime", "99:99"}, {"created", "garbage"}});
        broken["habits"] = list;
        QJsonObject log = broken.value("log").toObject();
        log["2026-13-45"] = QJsonObject{{id, QJsonObject{{"status", "done"}}}};
        log[iso(today.addDays(-1))] = QJsonObject{{id, QJsonObject{{"status", "won"}, {"reward", -9}}}};
        broken["log"] = log;
        copy.fromJson(broken);
        QCOMPARE(copy.count(), 2);
        QCOMPARE(copy.find("y")->reminderTime, QString("09:00"));
        QCOMPARE(copy.find("y")->created, today);
        QCOMPARE(copy.stats().value("totalCompleted").toInt(), 1);
    }

    void ancientDatesCannotFreezeTheApp() {
        Profile p;
        HabitBook book(&p);
        book.setToday(today);
        const QJsonObject evil{
            {"habits", QJsonArray{QJsonObject{{"id", "a"}, {"name", "A"}, {"created", "0001-01-01"}}}},
            {"log", QJsonObject{{"0001-01-02", QJsonObject{{"a", QJsonObject{{"status", "done"}}}}},
                                {"9999-01-01", QJsonObject{{"a", QJsonObject{{"status", "done"}}}}}}}};
        book.fromJson(evil);
        QCOMPARE(book.find("a")->created, today);
        QElapsedTimer timer;
        timer.start();
        book.stats();
        book.heatmap(104);
        QVERIFY(timer.elapsed() < 500);
        QCOMPARE(book.stats().value("totalCompleted").toInt(), 0);
    }

    // ---------------------------------------------------------------- catalog

    void catalogLoadsCleanly() {
        Catalog catalog;
        QVERIFY2(catalog.error().isEmpty(), qPrintable(catalog.error()));
        QVERIFY(catalog.variantIds().size() > 30);
        for (const auto &id : catalog.variantIds()) {
            const auto *v = catalog.variant(id);
            QVERIFY2(v->terrain.isEmpty() == !v->sprite.isEmpty(), qPrintable(id));
            if (!v->sprite.isEmpty())
                QVERIFY2(QFile::exists(":/sprites/" + v->sprite), qPrintable(v->sprite));
            QVERIFY2(v->price > 0, qPrintable(id));
            QVERIFY2(!catalog.text(v->name).isEmpty(), qPrintable(id));
        }
        // Every tray an item uses exists, and so does every category.
        QSet<QString> trays, categories;
        for (const auto &t : catalog.trayCategories())
            trays << t.toMap().value("id").toString();
        for (const auto &c : catalog.categories())
            categories << c.toMap().value("id").toString();
        for (const auto &v : catalog.shopItems({}, "newest", {}, false, 0)) {
            const auto *item = catalog.item(v.toMap().value("id").toString());
            QVERIFY2(trays.contains(item->tray), qPrintable(item->id));
            QVERIFY2(categories.contains(item->category), qPrintable(item->id));
        }
        QVERIFY(catalog.templates().size() >= 5);
    }

    void catalogTranslatesAndFallsBack() {
        Catalog catalog;
        QCOMPARE(catalog.text(catalog.variant("campfire")->name), QString("Campfire"));
        catalog.setLanguage("de");
        QCOMPARE(catalog.text(catalog.variant("campfire")->name), QString("Lagerfeuer"));
        catalog.setLanguage("ja"); // No Japanese names: English.
        QCOMPARE(catalog.text(catalog.variant("campfire")->name), QString("Campfire"));
        catalog.setLanguage("de-AT"); // Regional falls back to the base language.
        QCOMPARE(catalog.text(catalog.variant("campfire")->name), QString("Lagerfeuer"));
    }

    void shopSearchSortFilter() {
        Catalog catalog;
        catalog.setLanguage("de");
        // German and English both find it, and variants count as hits.
        QCOMPARE(catalog.shopItems("lager", "newest", {}, false, 0).size(), 1);
        QCOMPARE(catalog.shopItems("CAMPFIRE", "newest", {}, false, 0).size(), 1);
        QVERIFY(catalog.shopItems("klein", "newest", {}, false, 0).size() >= 2);
        const auto byPrice = catalog.shopItems({}, "priceLow", {}, false, 0);
        for (int i = 1; i < byPrice.size(); ++i)
            QVERIFY(byPrice.at(i - 1).toMap().value("price").toInt() <= byPrice.at(i).toMap().value("price").toInt());
        for (const auto &v : catalog.shopItems({}, "newest", {"terrain"}, false, 0))
            QCOMPARE(v.toMap().value("category").toString(), QString("terrain"));
        for (const auto &v : catalog.shopItems({}, "newest", {}, true, 12))
            QVERIFY(v.toMap().value("price").toInt() <= 12);
        QVERIFY(catalog.shopItems("zzzz", "newest", {}, false, 0).isEmpty());
    }

    void brokenCatalogIsReported() {
        QTemporaryDir dir;
        write(dir.filePath("items.json"), "{\"items\": [\n"
"            {\"id\": \"a\", \"variants\": [{\"id\": \"v\", \"price\": 1, \"sprite\": \"x.svg\"}]},\n"
"            {\"id\": \"a\", \"variants\": [{\"id\": \"w\", \"price\": 1, \"sprite\": \"x.svg\"}]},\n"
"            {\"id\": \"b\", \"variants\": [{\"id\": \"v\", \"price\": 1, \"sprite\": \"x.svg\"}]}]}");
        write(dir.filePath("templates.json"), "{not json");
        Catalog catalog(dir.filePath("items.json"), dir.filePath("templates.json"));
        QVERIFY(!catalog.error().isEmpty());
        QCOMPARE(catalog.variantIds().size(), 1);
        QVERIFY(catalog.templates().isEmpty());
    }

    // ----------------------------------------------------------------- island

    void freshIslandHasACamp() {
        Catalog catalog;
        Profile p;
        Island island(&catalog, &p);
        island.seed();
        QVERIFY(island.objects().size() >= 6);
        const QVariantMap spot = island.restSpot();
        QVERIFY(spot.contains("x"));
        QVERIFY(island.isWalkable(spot.value("x").toInt(), spot.value("y").toInt()));
        // Seeded items count as owned, so they can be picked up and put back.
        QCOMPARE(island.owned("nest"), 1);
        QCOMPARE(island.available("nest"), 0);
        // The island is in the middle with water all around.
        QVERIFY(Island::isBaseLand(13, 13));
        QVERIFY(!Island::isBaseLand(0, 0));
        QVERIFY(!Island::isBaseLand(Island::Size - 1, 13));
        QVERIFY(!Island::isBaseLand(-1, 5));
    }

    void objectModelChangesOnlyWhatChanged() {
        Catalog catalog;
        Profile p;
        Island island(&catalog, &p);
        island.seed();
        QAbstractListModel *model = island.objectModel();
        QCOMPARE(model->rowCount(), island.objects().size());

        QSignalSpy changed(model, &QAbstractItemModel::dataChanged);
        QSignalSpy inserted(model, &QAbstractItemModel::rowsInserted);
        QSignalSpy removed(model, &QAbstractItemModel::rowsRemoved);
        QSignalSpy ground(&island, &Island::groundChanged);
        const QVariantMap first = island.objects().first().toMap();
        const int uid = first.value("uid").toInt();
        // An empty land tile next to the camp.
        int tx = -1, ty = -1;
        for (int y = 10; y < 18 && tx < 0; ++y)
            for (int x = 10; x < 18 && tx < 0; ++x)
                if (island.isLand(x, y) && !island.objectAt(x, y)) { tx = x; ty = y; }
        QVERIFY(tx >= 0);
        QCOMPARE(island.move(uid, tx, ty), QString());
        // One row changed, nothing rebuilt, and the ground stays as it is.
        QCOMPARE(changed.size(), 1);
        QCOMPARE(inserted.size(), 0);
        QCOMPARE(removed.size(), 0);
        QCOMPARE(ground.size(), 0);
        const QModelIndex row = changed.first().first().value<QModelIndex>();
        QCOMPARE(row.data(ObjectModel::UidRole).toInt(), uid);
        QCOMPARE(row.data(ObjectModel::TileXRole).toInt(), tx);

        QVERIFY(island.remove(uid));
        QCOMPARE(removed.size(), 1);
        QCOMPARE(model->rowCount(), island.objects().size());
    }

    void buyingAndPlacing() {
        Catalog catalog;
        Profile p;
        Island island(&catalog, &p);
        island.seed();
        QCOMPARE(island.buy("campfire"), QString("fish"));
        QCOMPARE(island.owned("campfire"), 0);
        QCOMPARE(island.buy("does-not-exist"), QString("unknown"));
        p.reward(60, 0);
        QCOMPARE(island.buy("campfire"), QString());
        QCOMPARE(p.fish(), 10);
        QCOMPARE(island.canPlace("campfire", 0, 0), QString("water"));
        QCOMPARE(island.canPlace("campfire", 14, 13), QString("occupied")); // The nest.
        QCOMPARE(island.canPlace("campfire", 99, 99), QString("bounds"));
        QCOMPARE(island.place("campfire", 13, 14), QString());
        QCOMPARE(island.canPlace("campfire", 15, 15), QString("none")); // Only one owned.
        const int uid = island.objectAt(13, 14);
        QVERIFY(uid > 0);
        QCOMPARE(island.move(uid, 14, 13), QString("occupied")); // Onto the nest.
        QCOMPARE(island.move(uid, 0, 0), QString("water"));      // Into the sea.
        QCOMPARE(island.move(uid, -1, 0), QString("bounds"));
        QCOMPARE(island.move(9999, 15, 14), QString("unknown"));
        QCOMPARE(island.move(uid, 15, 14), QString());
        QVERIFY(island.flip(uid));
        QVERIFY(island.remove(uid));
        QCOMPARE(island.available("campfire"), 1);
        QVERIFY(!island.remove(uid));
    }

    void terrainGrowsTheIsland() {
        Catalog catalog;
        Profile p;
        Island island(&catalog, &p);
        island.seed();
        p.reward(100, 0);
        for (int i = 0; i < 3; ++i)
            QCOMPARE(island.buy("tile-sand"), QString());
        // Find a water tile next to the coast and one far out.
        int wx = -1, wy = -1;
        for (int x = 0; x < Island::Size && wx < 0; ++x)
            for (int y = 0; y < Island::Size; ++y)
                if (!island.isLand(x, y) && island.isLand(x + 1, y)) { wx = x; wy = y; break; }
        QVERIFY(wx >= 0);
        QCOMPARE(island.canPlace("tile-sand", 1, 1), QString("water"));
        QCOMPARE(island.place("tile-sand", wx, wy), QString());
        QVERIFY(island.isLand(wx, wy));
        QCOMPARE(island.canPlace("tile-sand", wx, wy), QString("terrain"));
        // Something standing on the new land keeps the tile from being lifted.
        p.reward(10, 0);
        island.buy("shell");
        QCOMPARE(island.place("shell", wx, wy), QString());
        QCOMPARE(island.removeTerrain(wx, wy), QString("occupied"));
        QVERIFY(island.remove(island.objectAt(wx, wy)));
        QCOMPARE(island.removeTerrain(wx, wy), QString());
        QVERIFY(!island.isLand(wx, wy));
        QCOMPARE(island.removeTerrain(wx, wy), QString("none"));
        QCOMPARE(island.available("tile-sand"), 3);
        // Terrain on base land just recolors it.
        QCOMPARE(island.place("tile-sand", 13, 13), QString());
        QCOMPARE(island.terrainKindAt(13, 13), QString("sand"));
    }

    void pathsAvoidObstacles() {
        Catalog catalog;
        Profile p;
        Island island(&catalog, &p);
        island.fromJson({}); // Bare island, nothing placed.
        QVERIFY(island.objects().isEmpty());
        const QVariantList straight = island.path(12, 13, 15, 13);
        QCOMPARE(straight.size(), 3);
        // A boulder in the way forces a detour.
        p.reward(100, 0);
        island.buy("boulder-small");
        QCOMPARE(island.place("boulder-small", 13, 13), QString());
        const QVariantList detour = island.path(12, 13, 15, 13);
        QVERIFY(detour.size() > 3);
        for (const auto &step : detour)
            QVERIFY(island.isWalkable(step.toMap().value("x").toInt(), step.toMap().value("y").toInt()));
        QVERIFY(island.path(12, 13, 0, 0).isEmpty()); // Water.
        QVERIFY(island.path(12, 13, 13, 13).isEmpty()); // Onto the boulder.
        // Plants do not block.
        island.buy("shell");
        QCOMPARE(island.place("shell", 14, 13), QString());
        QVERIFY(island.isWalkable(14, 13));
    }

    void islandLoadIsDefensive() {
        Catalog catalog;
        Profile p;
        Island island(&catalog, &p);
        const QJsonObject data{
            {"owned", QJsonObject{{"campfire", 1}, {"ghost-item", 5}, {"shell", -3}, {"tile-sand", 1}}},
            {"terrain", QJsonArray{QJsonObject{{"x", 1}, {"y", 1}, {"variant", "tile-sand"}},
                                   QJsonObject{{"x", 2}, {"y", 2}, {"variant", "tile-sand"}}}},
            {"objects", QJsonArray{
                QJsonObject{{"uid", 7}, {"variant", "campfire"}, {"x", 13}, {"y", 13}},
                QJsonObject{{"uid", 7}, {"variant", "campfire"}, {"x", 14}, {"y", 14}}, // Over the owned count.
                QJsonObject{{"uid", 8}, {"variant", "ghost-item"}, {"x", 12}, {"y", 12}},
                QJsonObject{{"uid", 9}, {"variant", "tile-sand"}, {"x", 12}, {"y", 12}}}}};
        island.fromJson(data);
        QCOMPARE(island.objects().size(), 1);
        QCOMPARE(island.owned("ghost-item"), 0);
        QCOMPARE(island.owned("shell"), 0);
        QVERIFY(island.isLand(1, 1));
        QVERIFY(!island.isLand(2, 2)); // Only one tile owned.
        // New objects never reuse a loaded uid.
        p.reward(10, 0);
        island.buy("shell");
        island.place("shell", 12, 13);
        QVERIFY(island.objectAt(12, 13) > 7);
    }

    // ------------------------------------------------------------------- game

    void gameStartsAndRoundTrips() {
        QTemporaryDir dir;
        const QString path = dir.filePath("nested/save.json");
        {
            Game game(path);
            game.load();
            QVERIFY(QFile::exists(path));
            QCOMPARE(game.profile()->fish(), 10);
            game.habits()->add({{"name", "Persist"}});
            game.island()->buy("shell");
            QVERIFY(game.save());
        }
        Game again(path);
        again.load();
        QVERIFY(again.loadError().isEmpty());
        QCOMPARE(again.habits()->count(), 1);
        QCOMPARE(again.profile()->fish(), 5);
        QCOMPARE(again.island()->owned("shell"), 1);
    }

    void corruptSaveIsKeptAside() {
        QTemporaryDir dir;
        const QString path = dir.filePath("save.json");
        write(path, "{ this is not json");
        Game game(path);
        game.load();
        QVERIFY(!game.loadError().isEmpty());
        const QStringList kept = QDir(dir.path()).entryList({"save.json.broken-*"});
        QCOMPARE(kept.size(), 1);
        QFile broken(dir.filePath(kept.first()));
        QVERIFY(broken.open(QIODevice::ReadOnly));
        QCOMPARE(broken.readAll(), QByteArray("{ this is not json"));
        QVERIFY(QFile::exists(path)); // A fresh save next to it.
    }

    void newerSaveIsNeverOverwritten() {
        QTemporaryDir dir;
        const QString path = dir.filePath("save.json");
        const QByteArray future = "{\"version\": 99, \"profile\": {\"fish\": 777}}";
        write(path, future);
        Game game(path);
        game.load();
        QVERIFY(!game.loadError().isEmpty());
        QVERIFY(!game.save());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), future);
    }

    void unwritableSaveIsReported() {
        QTemporaryDir dir;
        write(dir.filePath("blocker"), "a file where a directory should be");
        Game game(dir.filePath("blocker/save.json"));
        game.load();
        QVERIFY(!game.save());
        QVERIFY(!game.saveError().isEmpty());
    }

    // -------------------------------------------------------------- reminders

    void remindersFireOncePerDay() {
        Profile p;
        HabitBook book(&p);
        book.setToday(today);
        Reminders reminders(&book, &p);
        QStringList sent;
        reminders.setSender([&](const QString &title, const QString &) { sent << title; });
        const QString id = book.add({{"name", "Floss"}, {"reminder", true}, {"reminderTime", "21:15"}});
        p.setMorningReminder(true);
        p.setEveningReminder(true);

        reminders.check(QDateTime(today, QTime(8, 5)));
        QVERIFY(sent.isEmpty()); // Notifications are off.
        p.setNotifications(true);
        reminders.check(QDateTime(today, QTime(7, 59)));
        QVERIFY(sent.isEmpty());
        reminders.check(QDateTime(today, QTime(8, 5)));
        reminders.check(QDateTime(today, QTime(8, 10)));
        QCOMPARE(sent.size(), 1);
        reminders.check(QDateTime(today, QTime(9, 0))); // Window over.
        QCOMPARE(sent.size(), 1);
        reminders.check(QDateTime(today, QTime(20, 1)));
        QCOMPARE(sent.size(), 2);
        // Done before its time: no habit reminder.
        book.setStatus(id, iso(today), "done");
        reminders.check(QDateTime(today, QTime(21, 20)));
        QCOMPARE(sent.size(), 2);
        // Next day everything is due again.
        reminders.check(QDateTime(today.addDays(1), QTime(8, 1)));
        QCOMPARE(sent.size(), 3);
    }

    void plannedRemindersCoverTheComingDays() {
        Profile p;
        HabitBook book(&p);
        book.setToday(today);
        Reminders reminders(&book, &p);
        const QString id = book.add({{"name", "Floss"}, {"reminder", true}, {"reminderTime", "21:15"}});
        p.setMorningReminder(true);
        p.setEveningReminder(true);
        const QDateTime noon(today, QTime(12, 0));
        QVERIFY(reminders.planned(noon, 3).isEmpty()); // Notifications are off.

        p.setNotifications(true);
        auto plan = reminders.planned(noon, 3);
        // Today's morning has passed: evening + habit today, then all three
        // on each of the next two days, in time order.
        QCOMPARE(plan.size(), 8);
        QCOMPARE(plan.first().key, "evening:" + iso(today));
        QCOMPARE(plan.at(1).key, "habit:" + id + ":" + iso(today));
        QCOMPARE(plan.at(2).key, "morning:" + iso(today.addDays(1)));
        for (int i = 1; i < plan.size(); ++i)
            QVERIFY(plan.at(i - 1).at <= plan.at(i).at);

        // Done today: no habit or evening reminder today, later days unchanged.
        book.setStatus(id, iso(today), "done");
        plan = reminders.planned(noon, 3);
        QCOMPARE(plan.size(), 6);
        QCOMPARE(plan.first().key, "morning:" + iso(today.addDays(1)));
    }

    void eveningSkipsWhenAllDoneAndLateRemindersWork() {
        Profile p;
        HabitBook book(&p);
        book.setToday(today);
        Reminders reminders(&book, &p);
        QStringList sent;
        reminders.setSender([&](const QString &title, const QString &) { sent << title; });
        p.setNotifications(true);
        p.setEveningReminder(true);
        const QString late = book.add({{"name", "Late"}, {"reminder", true}, {"reminderTime", "23:50"}});
        reminders.check(QDateTime(today, QTime(23, 59, 30)));
        QCOMPARE(sent, QStringList{"Late"}); // Past 20:30, so no evening one.
        book.setStatus(late, iso(today), "done");
        // The next evening it is open again (nothing ticked for the 19th).
        reminders.check(QDateTime(today.addDays(1), QTime(20, 5)));
        QCOMPARE(sent.size(), 2);
    }

    void firedRemindersSurviveARestart() {
        Profile p;
        HabitBook book(&p);
        book.setToday(today);
        p.setNotifications(true);
        p.setEveningReminder(true);
        book.add({{"name", "Floss"}});
        QStringList sent;
        auto sender = [&](const QString &title, const QString &) { sent << title; };
        Reminders first(&book, &p);
        first.setSender(sender);
        first.check(QDateTime(today, QTime(20, 5)));
        QCOMPARE(sent.size(), 1);
        // A new process inside the same window remembers it from the save...
        Reminders again(&book, &p);
        again.setSender(sender);
        again.fromJson(first.toJson());
        again.check(QDateTime(today, QTime(20, 10)));
        QCOMPARE(sent.size(), 1);
        // ...which is what keeps it from sending it twice.
        Reminders forgetful(&book, &p);
        forgetful.setSender(sender);
        forgetful.check(QDateTime(today, QTime(20, 10)));
        QCOMPARE(sent.size(), 2);
    }

    // ----------------------------------------------------------------- updater

    void updaterReadsReleaseInfo() {
        // version.json: a release built for a newer Qt than this system's is
        // left out (an older known one stays offered); unsafe file names are refused.
        Updater updater(nullptr, QString(), 5);
        const auto release = [](int build, const QByteArray &qt) {
            return "{\"build\":" + QByteArray::number(build) + ",\"version\":\"0.2." + QByteArray::number(build)
                   + "\",\"assets\":{\"" + Updater::platformKey().toUtf8() + "\":{\"file\":\"pengu.pkg\",\"qt\":\"" + qt + "\"}}}";
        };
        QVERIFY(updater.parseRelease(release(7, "99.0")));
        QCOMPARE(updater.latestVersion(), QString());
        QVERIFY(updater.parseRelease(release(7, "6.0")));
        QCOMPARE(updater.latestVersion(), QString("0.2.7"));
        QVERIFY(updater.parseRelease(release(8, "")));
        QCOMPARE(updater.latestVersion(), QString("0.2.8"));
        QVERIFY(updater.parseRelease(release(9, "99.0")));
        QCOMPARE(updater.latestVersion(), QString("0.2.8"));
        QVERIFY(!updater.parseRelease("{\"build\":10,\"assets\":{\"linux\":{\"file\":\"../x\"},\"android\":{\"file\":\"../x\"}}}"));
    }

    // ------------------------------------------------- theme and translations

    // ---------------------------------------------------------------- account

    // What Supabase answers when a code is right: a session for user u1.
    static QByteArray session(const QString &access, const QString &refresh, int expiresIn = 3600) {
        const QJsonObject user{{"id", "u1"}, {"email", "lena@example.com"}};
        return QJsonDocument(QJsonObject{{"access_token", access}, {"token_type", "bearer"},
                                         {"refresh_token", refresh}, {"expires_in", expiresIn},
                                         {"user", user}}).toJson(QJsonDocument::Compact);
    }

    // Signs in through the fake server's /otp and /verify.
    static void signIn(Account &account) {
        account.sendCode("lena@example.com");
        QTRY_COMPARE(account.state(), QString("codeSent"));
        account.verifyCode("123456");
        QTRY_COMPARE(account.state(), QString("signedIn"));
    }

    static QByteArray contents(const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    void signInWithEmailCode() {
        QTemporaryDir dir;
        FakeServer server;
        server.handler = [](const FakeServer::Request &r) -> FakeServer::Reply {
            if (r.path == "/auth/v1/otp")
                return {200, "{}"};
            if (r.path == "/auth/v1/verify")
                return {200, session("a1", "r1")};
            return {404, "{}"};
        };
        const QString store = Account::storePathFor(dir.filePath("pengu.json"));
        QCOMPARE(store, dir.filePath("account.json"));
        Account account(store, server.url(), "test-key", "test/pengu");
        QVERIFY(account.configured());
        QCOMPARE(account.state(), QString("signedOut"));

        account.sendCode("Lena@Example.com ");
        QTRY_COMPARE(account.state(), QString("codeSent"));
        QCOMPARE(account.pendingEmail(), QString("lena@example.com"));
        QCOMPARE(server.requests.size(), 1);
        const FakeServer::Request otp = server.requests[0];
        QCOMPARE(otp.method, QString("POST"));
        QCOMPARE(otp.path, QString("/auth/v1/otp"));
        QCOMPARE(otp.headers.value("apikey"), QString("test-key"));
        QVERIFY(!otp.headers.contains("authorization"));
        QCOMPARE(otp.json(), (QJsonObject{{"email", "lena@example.com"}, {"create_user", true}}));

        account.verifyCode(" 123 456 ");
        QTRY_COMPARE(account.state(), QString("signedIn"));
        const FakeServer::Request verify = server.requests[1];
        QCOMPARE(verify.path, QString("/auth/v1/verify"));
        QCOMPARE(verify.json(), (QJsonObject{{"type", "email"}, {"email", "lena@example.com"}, {"token", "123456"}}));
        QCOMPARE(account.userId(), QString("u1"));
        QCOMPARE(account.email(), QString("lena@example.com"));
        QVERIFY(!account.busy());
        QCOMPARE(account.error(), QString());

        // Still signed in after a restart, from a file only the user can read.
        Account again(store, server.url(), "test-key", "test/pengu");
        QCOMPARE(again.state(), QString("signedIn"));
        QCOMPARE(again.userId(), QString("u1"));
        const QFileDevice::Permissions perms = QFile::permissions(store);
        QVERIFY(perms & QFileDevice::ReadOwner && perms & QFileDevice::WriteOwner);
        QVERIFY(!(perms & (QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ReadOther | QFileDevice::WriteOther)));
        QVERIFY(!QFile::exists(dir.filePath("pengu.json")));
    }

    void wrongCodeAndRateLimitAreReported() {
        QTemporaryDir dir;
        FakeServer server;
        FakeServer::Reply otpReply{200, "{}"};
        server.handler = [&](const FakeServer::Request &r) -> FakeServer::Reply {
            if (r.path == "/auth/v1/otp")
                return otpReply;
            return {403, "{\"code\":403,\"error_code\":\"otp_expired\",\"msg\":\"Token has expired or is invalid\"}"};
        };
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        account.sendCode("lena@example.com");
        QTRY_COMPARE(account.state(), QString("codeSent"));

        account.verifyCode("654321");
        QTRY_COMPARE(account.error(), QString("code_wrong"));
        QCOMPARE(account.state(), QString("codeSent"));
        QVERIFY(!account.busy());

        otpReply = {429, "{\"code\":429,\"error_code\":\"over_email_send_rate_limit\",\"msg\":\"wait\"}"};
        account.sendCode("lena@example.com");
        QTRY_COMPARE(account.error(), QString("rate_limit"));
        QCOMPARE(account.state(), QString("codeSent"));

        otpReply = {400, "{\"code\":400,\"error_code\":\"email_address_not_authorized\",\"msg\":\"no\"}"};
        account.sendCode("lena@example.com");
        QTRY_COMPARE(account.error(), QString("email_not_authorized"));

        // Checked before anything is sent; each failure is reported, also
        // the same one twice (the screen shows each as a message).
        QTRY_VERIFY(!account.busy());
        const qsizetype sent = server.requests.size();
        QSignalSpy notices(&account, &Account::notice);
        account.sendCode("nope");
        QCOMPARE(account.error(), QString("email_invalid"));
        QCOMPARE(account.errorMessage(), Account::message("email_invalid"));
        account.sendCode("nope");
        QCOMPARE(notices.count(), 2);
        QCOMPARE(notices[1][0].toString(), Account::message("email_invalid"));
        QCOMPARE(notices[1][1].toBool(), true);
        account.verifyCode("12ab");
        QCOMPARE(account.error(), QString("code_wrong"));
        account.clearError();
        QCOMPARE(account.error(), QString());
        QCOMPARE(account.errorMessage(), QString());
        QTest::qWait(50);
        QCOMPARE(server.requests.size(), sent);
    }

    void refreshesAnExpiredSession() {
        QTemporaryDir dir;
        FakeServer server;
        QString refreshed = "a2";
        bool rejectA2 = false, rejectAll = false;
        server.handler = [&](const FakeServer::Request &r) -> FakeServer::Reply {
            if (r.path == "/auth/v1/otp")
                return {200, "{}"};
            if (r.path == "/auth/v1/verify")
                return {200, session("a1", "r1", 0)};
            if (r.path == "/auth/v1/token?grant_type=refresh_token")
                return {200, session(refreshed, "r-" + refreshed)};
            const QString bearer = r.headers.value("authorization");
            if (r.path.startsWith("/rest/") && (rejectAll || (rejectA2 && bearer == "Bearer a2")))
                return {401, "{\"code\":\"PGRST303\",\"message\":\"JWT expired\"}"};
            if (r.path == "/rest/v1/rpc/me")
                return {200, "{\"id\":\"u1\",\"username\":null}"};
            if (r.path == "/rest/v1/rpc/list_friends")
                return {200, "[]"};
            if (r.path == "/rest/v1/rpc/set_username")
                return {200, QJsonDocument(QJsonObject{{"username", r.json().value("new_username")}}).toJson()};
            return {404, "{}"};
        };
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        signIn(account);

        // Signing in loads the username and friends, but the token has
        // already expired: one refresh serves both calls.
        QTRY_COMPARE(server.paths().count("/rest/v1/rpc/list_friends"), 1);
        QTRY_COMPARE(server.paths().count("/rest/v1/rpc/me"), 1);
        QCOMPARE(server.paths().count("/auth/v1/token?grant_type=refresh_token"), 1);
        for (const FakeServer::Request &r : std::as_const(server.requests)) {
            if (r.path.startsWith("/auth/v1/token"))
                QCOMPARE(r.json(), (QJsonObject{{"refresh_token", "r1"}}));
            if (r.path.startsWith("/rest/")) {
                QCOMPARE(r.headers.value("authorization"), QString("Bearer a2"));
                QCOMPARE(r.headers.value("apikey"), QString("test-key"));
            }
        }

        // A valid token is used as it is.
        QTRY_VERIFY(!account.busy());
        const qsizetype before = server.requests.size();
        account.chooseUsername("lena");
        QTRY_COMPARE(account.username(), QString("lena"));
        QCOMPARE(server.paths().mid(before), QStringList{"/rest/v1/rpc/set_username"});

        // A 401 refreshes once and tries again.
        rejectA2 = true;
        refreshed = "a3";
        const qsizetype second = server.requests.size();
        account.chooseUsername("lena2");
        QTRY_COMPARE(account.username(), QString("lena2"));
        QCOMPARE(server.paths().mid(second), (QStringList{"/rest/v1/rpc/set_username", "/auth/v1/token?grant_type=refresh_token", "/rest/v1/rpc/set_username"}));
        QCOMPARE(server.requests.last().headers.value("authorization"), QString("Bearer a3"));

        // A second 401 is an error, not a loop.
        rejectAll = true;
        const qsizetype third = server.requests.size();
        account.chooseUsername("lena3");
        QTRY_COMPARE(account.error(), QString("server"));
        QTest::qWait(100);
        QCOMPARE(account.username(), QString("lena2"));
        QCOMPARE(server.requests.size(), third + 3);
        QCOMPARE(account.state(), QString("signedIn"));
        QVERIFY(!account.busy());
    }

    void revokedSessionSignsOut() {
        QTemporaryDir dir;
        FakeServer server;
        server.handler = [&](const FakeServer::Request &r) -> FakeServer::Reply {
            if (r.path == "/auth/v1/otp")
                return {200, "{}"};
            if (r.path == "/auth/v1/verify")
                return {200, session("a1", "r1", 0)};
            if (r.path.startsWith("/auth/v1/token"))
                return {400, "{\"code\":400,\"error_code\":\"refresh_token_not_found\",\"msg\":\"Invalid Refresh Token\"}"};
            return {200, "{}"};
        };
        const QString store = dir.filePath("account.json");
        Account account(store, server.url(), "test-key", "test/pengu");
        // Signing in loads the username, which needs a refresh first.
        signIn(account);
        QTRY_COMPARE(account.state(), QString("signedOut"));
        QCOMPARE(account.error(), QString("signed_out"));
        QVERIFY(!account.usernameKnown());
        QVERIFY(!contents(store).contains("r1"));
        QVERIFY(!contents(store).contains("a1"));
        QCOMPARE(account.userId(), QString());
        QVERIFY(!server.paths().contains("/rest/v1/rpc/me"));
    }

    void networkFailureIsReported() {
        QTemporaryDir dir;
        QString url;
        {
            FakeServer closed;
            url = closed.url();
        }
        Account account(dir.filePath("account.json"), url, "test-key", "test/pengu");
        account.sendCode("lena@example.com");
        QVERIFY(account.busy());
        QTRY_COMPARE(account.error(), QString("network"));
        QVERIFY(!account.busy());
        QCOMPARE(account.state(), QString("signedOut"));
    }

    void signOutForgetsTheSession() {
        QTemporaryDir dir;
        FakeServer server;
        server.handler = [](const FakeServer::Request &r) -> FakeServer::Reply {
            if (r.path == "/auth/v1/verify")
                return {200, session("a1", "r1")};
            if (r.path.startsWith("/auth/v1/logout"))
                return {204, ""};
            return {200, "{}"};
        };
        const QString store = dir.filePath("account.json");
        Account account(store, server.url(), "test-key", "test/pengu");
        signIn(account);
        account.signOut();
        QCOMPARE(account.state(), QString("signedOut"));
        QCOMPARE(account.userId(), QString());
        QCOMPARE(account.email(), QString());
        QTRY_VERIFY(server.paths().contains("/auth/v1/logout?scope=local"));
        QCOMPARE(server.requests.last().headers.value("authorization"), QString("Bearer a1"));
        QVERIFY(!contents(store).contains("r1"));
        Account again(store, server.url(), "test-key", "test/pengu");
        QCOMPARE(again.state(), QString("signedOut"));
    }

    void brokenSessionFileIsIgnored() {
        QTemporaryDir dir;
        const QString store = dir.filePath("account.json");
        write(store, "garbage");
        Account account(store, "http://127.0.0.1:9", "test-key", "test/pengu");
        QCOMPARE(account.state(), QString("signedOut"));

        // Without a server address the account stays switched off.
        Account off(dir.filePath("other.json"), "", "", "test/pengu");
        QVERIFY(!off.configured());
        off.sendCode("lena@example.com");
        QCOMPARE(off.state(), QString("signedOut"));
        QVERIFY(!off.busy());

        write(dir.filePath("server.json"), "{\"url\": \" https://abc.supabase.co/ \", \"key\": \"sb_publishable_x\"}");
        QCOMPARE(Account::readServer(dir.filePath("server.json")), qMakePair(QString("https://abc.supabase.co"), QString("sb_publishable_x")));
        QCOMPARE(Account::readServer(dir.filePath("missing.json")), qMakePair(QString(), QString()));
        // The shipped file is valid JSON; empty until the server is set up.
        QFile shipped(":/data/server.json");
        QVERIFY(shipped.open(QIODevice::ReadOnly));
        QVERIFY(QJsonDocument::fromJson(shipped.readAll()).isObject());
    }

    // A fake Supabase whose database answers come from `replies`, by path.
    static void serve(FakeServer &server, QHash<QString, FakeServer::Reply> &replies) {
        server.handler = [&replies](const FakeServer::Request &r) -> FakeServer::Reply {
            if (r.path == "/auth/v1/verify")
                return {200, session("a1", "r1")};
            return replies.value(r.path, FakeServer::Reply{200, "{}"});
        };
    }

    static QString friendLink(const QString &code) {
        return "https://github.com/test/pengu/releases/latest#pengu-friend=" + code;
    }

    void everyAccountErrorHasItsOwnMessage() {
        const QStringList codes{"network", "email_invalid", "email_not_authorized", "rate_limit",
                                "code_wrong", "signed_out", "username_invalid", "username_taken",
                                "no_username", "code_invalid", "own_code", "not_a_code"};
        const QString fallback = Account::message("server");
        QSet<QString> seen{fallback};
        for (const QString &code : codes) {
            const QString text = Account::message(code);
            QVERIFY2(!seen.contains(text), qPrintable(code));
            seen.insert(text);
        }
        QCOMPARE(Account::message("something_new"), fallback);
    }

    void scannedTextIsChecked() {
        const QString code = "0123456789abcdef0123456789abcdef";
        QCOMPARE(Account::friendLinkFor("test/pengu", code), friendLink(code));
        QCOMPARE(Account::parseFriendCode(friendLink(code)), code);
        QCOMPARE(Account::parseFriendCode(code), code);
        QCOMPARE(Account::parseFriendCode("  " + code.toUpper() + "\n"), code);
        QCOMPARE(Account::parseFriendCode("https://example.com"), QString());
        QCOMPARE(Account::parseFriendCode("hello"), QString());
        QCOMPARE(Account::parseFriendCode(QString()), QString());
        QCOMPARE(Account::parseFriendCode(code.left(31)), QString());
        QCOMPARE(Account::parseFriendCode(friendLink(code + "0")), QString());
        QCOMPARE(Account::parseFriendCode(friendLink("0123456789abcdef0123456789abcdeg")), QString());

        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        serve(server, replies);
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        signIn(account);
        QTRY_COMPARE(server.paths().count("/rest/v1/rpc/list_friends"), 1);
        const qsizetype sent = server.requests.size();
        account.addFriend("hello");
        QCOMPARE(account.error(), QString("not_a_code"));
        QTest::qWait(50);
        QCOMPARE(server.requests.size(), sent);
    }

    void usernameIsChosen() {
        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":null}"};
        replies["/rest/v1/rpc/list_friends"] = {200, "[]"};
        replies["/rest/v1/rpc/set_username"] = {200, "{\"username\":\"lena\"}"};
        serve(server, replies);
        const QString store = dir.filePath("account.json");
        Account account(store, server.url(), "test-key", "test/pengu");
        signIn(account);
        // Signing in loads the username and the friends.
        QTRY_VERIFY(server.paths().contains("/rest/v1/rpc/list_friends"));
        QVERIFY(server.paths().contains("/rest/v1/rpc/me"));
        QCOMPARE(account.username(), QString());

        QSignalSpy saved(&account, &Account::usernameSaved);
        account.chooseUsername(" Lena ");
        QTRY_COMPARE(account.username(), QString("lena"));
        QCOMPARE(saved.count(), 1);
        QCOMPARE(server.requests.last().path, QString("/rest/v1/rpc/set_username"));
        QCOMPARE(server.requests.last().json(), (QJsonObject{{"new_username", "lena"}}));
        QCOMPARE(Account(store, server.url(), "test-key", "test/pengu").username(), QString("lena"));

        QTRY_VERIFY(!account.busy());
        const qsizetype sent = server.requests.size();
        account.chooseUsername("ab");
        QCOMPARE(account.error(), QString("username_invalid"));
        account.chooseUsername("lena-1");
        QCOMPARE(account.error(), QString("username_invalid"));
        QTest::qWait(50);
        QCOMPARE(server.requests.size(), sent);

        replies["/rest/v1/rpc/set_username"] = {400, "{\"code\":\"P0001\",\"message\":\"username_taken\",\"details\":null,\"hint\":null}"};
        account.chooseUsername("max");
        QTRY_COMPARE(account.error(), QString("username_taken"));
        QCOMPARE(account.username(), QString("lena"));
        QCOMPARE(saved.count(), 1);
    }

    void friendCodeBecomesALink() {
        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":\"lena\"}"};
        replies["/rest/v1/rpc/list_friends"] = {200, "[]"};
        replies["/rest/v1/rpc/create_friend_code"] = {200, "{\"code\":\"0123456789abcdef0123456789abcdef\",\"expires_at\":\"2026-12-10T12:10:00.123456+00:00\"}"};
        serve(server, replies);
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        signIn(account);
        QTRY_COMPARE(account.username(), QString("lena"));
        QCOMPARE(account.friendLink(), QString());

        account.newFriendCode();
        QTRY_COMPARE(account.friendLink(), friendLink("0123456789abcdef0123456789abcdef"));
        QCOMPARE(account.friendCodeExpires().toSecsSinceEpoch(),
                 QDateTime(QDate(2026, 12, 10), QTime(12, 10), QTimeZone::UTC).toSecsSinceEpoch());

        account.signOut();
        QCOMPARE(account.friendLink(), QString());
        QCOMPARE(account.username(), QString());
    }

    void scanningAddsAFriend() {
        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":\"max\"}"};
        replies["/rest/v1/rpc/list_friends"] = {200, "[]"};
        replies["/rest/v1/rpc/redeem_friend_code"] = {200, "{\"id\":\"u2\",\"username\":\"lena\",\"added\":true}"};
        serve(server, replies);
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        signIn(account);
        QTRY_COMPARE(account.username(), QString("max"));
        QTRY_VERIFY(!account.busy());

        replies["/rest/v1/rpc/list_friends"] = {200, "[{\"id\":\"u2\",\"username\":\"lena\",\"since\":\"2026-12-10T12:00:00+00:00\"}]"};
        QSignalSpy added(&account, &Account::friendAdded);
        QSignalSpy announced(&account, &Account::newFriends);
        QSignalSpy notices(&account, &Account::notice);
        const QString code = "0123456789abcdef0123456789abcdef";
        account.addFriend(friendLink(code));
        QTRY_COMPARE(added.count(), 1);
        QCOMPARE(added[0][0].toString(), QString("lena"));
        QCOMPARE(added[0][1].toBool(), true);
        QCOMPARE(notices.count(), 1);
        QCOMPARE(notices[0][0].toString(), QString("You and lena are friends now."));
        QCOMPARE(notices[0][1].toBool(), false);
        const auto redeem = std::find_if(server.requests.begin(), server.requests.end(), [](const FakeServer::Request &r) {
            return r.path == "/rest/v1/rpc/redeem_friend_code";
        });
        QVERIFY(redeem != server.requests.end());
        QCOMPARE(redeem->json(), (QJsonObject{{"friend_code", code}}));
        QTRY_COMPARE(account.friends().size(), 1);
        QCOMPARE(account.friends()[0].toMap().value("username").toString(), QString("lena"));
        QCOMPARE(account.friends()[0].toMap().value("id").toString(), QString("u2"));
        // The friend you just scanned is not announced a second time.
        QTest::qWait(100);
        QCOMPARE(announced.count(), 0);

        replies["/rest/v1/rpc/redeem_friend_code"] = {400, "{\"code\":\"P0001\",\"message\":\"own_code\"}"};
        account.addFriend(friendLink(code));
        QTRY_COMPARE(account.error(), QString("own_code"));
        replies["/rest/v1/rpc/redeem_friend_code"] = {400, "{\"code\":\"P0001\",\"message\":\"code_invalid\"}"};
        account.addFriend(code);
        QTRY_COMPARE(account.error(), QString("code_invalid"));
        QCOMPARE(added.count(), 1);
    }

    void newFriendsAreAnnounced() {
        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":\"lena\"}"};
        replies["/rest/v1/rpc/list_friends"] = {200, "[{\"id\":\"u3\",\"username\":\"carl\"}]"};
        serve(server, replies);
        const QString store = dir.filePath("account.json");
        Account account(store, server.url(), "test-key", "test/pengu");
        QSignalSpy announced(&account, &Account::newFriends);
        signIn(account);
        // The first list after signing in is not news.
        QTRY_COMPARE(account.friends().size(), 1);
        QCOMPARE(announced.count(), 0);

        replies["/rest/v1/rpc/list_friends"] = {200, "[{\"id\":\"u3\",\"username\":\"carl\"},{\"id\":\"u2\",\"username\":\"max\"}]"};
        account.refreshFriends();
        QTRY_COMPARE(account.friends().size(), 2);
        QCOMPARE(announced.count(), 1);
        QCOMPARE(announced[0][0].toStringList(), QStringList{"max"});
        // Kept for showing the list before the server answers.
        QCOMPARE(Account(store, server.url(), "test-key", "test/pengu").friends().size(), 2);

        replies["/rest/v1/rpc/list_friends"] = {200, "[{\"id\":\"u2\",\"username\":\"max\"}]"};
        account.refreshFriends();
        QTRY_COMPARE(account.friends().size(), 1);
        QCOMPARE(announced.count(), 1);
    }

    void removingAFriend() {
        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":\"lena\"}"};
        replies["/rest/v1/rpc/list_friends"] = {200, "[{\"id\":\"u2\",\"username\":\"max\"},{\"id\":\"u3\",\"username\":\"carl\"}]"};
        replies["/rest/v1/rpc/remove_friend"] = {204, ""};
        serve(server, replies);
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        signIn(account);
        QTRY_COMPARE(account.friends().size(), 2);
        account.removeFriend("u2");
        QTRY_COMPARE(account.friends().size(), 1);
        QCOMPARE(account.friends()[0].toMap().value("username").toString(), QString("carl"));
        QCOMPARE(server.requests.last().json(), (QJsonObject{{"friend_id", "u2"}}));
    }

    void deletingTheAccountSignsOut() {
        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":\"lena\"}"};
        replies["/rest/v1/rpc/list_friends"] = {200, "[{\"id\":\"u2\",\"username\":\"max\"}]"};
        replies["/rest/v1/rpc/delete_account"] = {500, "{\"message\":\"boom\"}"};
        serve(server, replies);
        const QString store = dir.filePath("account.json");
        Account account(store, server.url(), "test-key", "test/pengu");
        QSignalSpy deleted(&account, &Account::accountDeleted);
        signIn(account);
        QTRY_COMPARE(account.friends().size(), 1);

        // A failure keeps the account.
        account.deleteAccount();
        QTRY_COMPARE(account.error(), QString("server"));
        QCOMPARE(account.state(), QString("signedIn"));
        QCOMPARE(deleted.count(), 0);

        replies["/rest/v1/rpc/delete_account"] = {204, ""};
        account.deleteAccount();
        QTRY_COMPARE(account.state(), QString("signedOut"));
        QCOMPARE(deleted.count(), 1);
        QCOMPARE(account.friends().size(), 0);
        QVERIFY(!contents(store).contains("r1"));
        QVERIFY(!contents(store).contains("max"));
    }

    void onlyARevokedSessionSignsOut() {
        // A rate limit or a restricted project is no reason to sign out.
        QTemporaryDir dir;
        FakeServer server;
        FakeServer::Reply refreshReply{429, "{\"code\":429,\"error_code\":\"over_request_rate_limit\",\"msg\":\"slow down\"}"};
        server.handler = [&](const FakeServer::Request &r) -> FakeServer::Reply {
            if (r.path == "/auth/v1/otp")
                return {200, "{}"};
            if (r.path == "/auth/v1/verify")
                return {200, session("a1", "r1", 0)};
            if (r.path.startsWith("/auth/v1/token"))
                return refreshReply;
            return {200, "{}"};
        };
        const QString store = dir.filePath("account.json");
        Account account(store, server.url(), "test-key", "test/pengu");
        signIn(account);
        QTRY_VERIFY(server.paths().contains("/auth/v1/token?grant_type=refresh_token"));
        QTRY_VERIFY(!account.busy());

        account.chooseUsername("lena");
        QTRY_COMPARE(account.error(), QString("rate_limit"));
        QCOMPARE(account.state(), QString("signedIn"));
        QVERIFY(contents(store).contains("r1"));

        refreshReply = {402, "{\"message\":\"project restricted\"}"};
        account.chooseUsername("lena");
        QTRY_COMPARE(account.error(), QString("server"));
        QCOMPARE(account.state(), QString("signedIn"));
        QVERIFY(contents(store).contains("r1"));
    }

    void usernameIsKnownOnlyOnceLoaded() {
        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        replies["/rest/v1/rpc/me"] = {500, "{\"message\":\"boom\"}"};
        replies["/rest/v1/rpc/list_friends"] = {200, "[]"};
        serve(server, replies);
        const QString store = dir.filePath("account.json");
        Account account(store, server.url(), "test-key", "test/pengu");
        signIn(account);
        // Not loaded (yet, or it failed): not the same as having none, so
        // the screen doesn't ask for a new name.
        QVERIFY(!account.usernameKnown());
        QTRY_VERIFY(server.paths().contains("/rest/v1/rpc/me"));
        QTest::qWait(100);
        QVERIFY(!account.usernameKnown());

        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":null}"};
        account.refresh();
        QTRY_VERIFY(account.usernameKnown());
        QCOMPARE(account.username(), QString());

        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":\"lena\"}"};
        account.refresh();
        QTRY_COMPARE(account.username(), QString("lena"));
        // Kept across restarts.
        QVERIFY(Account(store, server.url(), "test-key", "test/pengu").usernameKnown());

        // An answer that isn't about this user changes nothing.
        replies["/rest/v1/rpc/me"] = {200, "[]"};
        account.refresh();
        QTest::qWait(150);
        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"someone-else\",\"username\":null}"};
        account.refresh();
        QTest::qWait(150);
        QCOMPARE(account.username(), QString("lena"));
        QVERIFY(account.usernameKnown());
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#FFD60A"));
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        write(dir.path() + "/language", "de\n");
        Translator translator(dir.path() + "/language", ":/i18n");
        QCOMPARE(translator.language(), QString("de"));
        QCOMPARE(translator.translate("Main", "Shop"), QString("Shop"));
        QCOMPARE(translator.translate("Main", "Settings"), QString("Einstellungen"));
    }

    void everyStringIsTranslatedToGerman() {
        // Collects qsTr("…") and tr("…") from the sources and checks de.json.
        QFile catalogFile(":/i18n/de.json");
        QVERIFY(catalogFile.open(QIODevice::ReadOnly));
        const QJsonObject de = QJsonDocument::fromJson(catalogFile.readAll()).object();
        QVERIFY(!de.isEmpty());
        const QRegularExpression call("\\b(?:qsTr|tr)\\(\"((?:[^\"\\\\]|\\\\.)*)\"");
        QStringList missing;
        const QDir src(PENGU_SOURCE_DIR);
        QStringList files;
        for (const auto &f : QDir(src.filePath("qml")).entryList({"*.qml"}))
            files << src.filePath("qml/" + f);
        for (const auto &f : src.entryList({"*.cpp"}))
            files << src.filePath(f);
        QVERIFY(files.size() > 20);
        for (const auto &path : files) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QString text = QString::fromUtf8(file.readAll());
            for (auto it = call.globalMatch(text); it.hasNext();) {
                QString key = it.next().captured(1);
                key.replace("\\\"", "\"").replace("\\\\", "\\");
                if (!de.contains(key))
                    missing << QFileInfo(path).fileName() + ": " + key;
            }
        }
        missing.removeDuplicates();
        QVERIFY2(missing.isEmpty(), qPrintable("\n" + missing.join("\n")));
    }
};

QTEST_MAIN(PenguTests)
#include "pengu_tests.moc"
