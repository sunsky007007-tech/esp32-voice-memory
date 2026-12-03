#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "mem_storage.h"
#include "vm_idea.h"
#include "vm_knowledge.h"
#include "vm_rrule.h"
#include "vm_service.h"
#include "vm_time.h"
#include "vm_todo.h"
#include "vm_util.h"

namespace {

int g_checks = 0;
int g_failures = 0;

#define CHECK(condition)                                                           \
    do {                                                                           \
        ++g_checks;                                                                \
        if (!(condition)) {                                                        \
            ++g_failures;                                                          \
            std::printf("  [FAIL] %s:%d  %s\n", __FILE__, __LINE__, #condition);    \
        }                                                                          \
    } while (0)

#define CHECK_EQ(actual, expected)                                                 \
    do {                                                                           \
        ++g_checks;                                                                \
        auto a_ = (actual);                                                        \
        auto e_ = (expected);                                                      \
        if (!(a_ == e_)) {                                                         \
            ++g_failures;                                                          \
            std::printf("  [FAIL] %s:%d  %s == %s\n", __FILE__, __LINE__, #actual, \
                        #expected);                                                \
        }                                                                          \
    } while (0)

class FixedClock : public vm::Clock {
  public:
    explicit FixedClock(vm::DateTime dt) : now_(dt) {}
    vm::DateTime Now() const override { return now_; }
    void Set(vm::DateTime dt) { now_ = dt; }
    void AddDays(int days) { now_ = vm::AddDays(now_, days); }

  private:
    vm::DateTime now_;
};

vm::DateTime MakeTime(int y, int m, int d, int hh = 0, int mm = 0) {
    vm::DateTime dt;
    dt.year = y;
    dt.month = m;
    dt.day = d;
    dt.hour = hh;
    dt.minute = mm;
    return dt;
}

void TestTime() {
    std::printf("[time]\n");
    vm::DateTime dt;
    CHECK(vm::ParseDate("2026-12-03", dt));
    CHECK_EQ(vm::FormatDate(dt), std::string("2026-12-03"));
    CHECK(vm::ParseDate("2026-1-5", dt));
    CHECK_EQ(vm::FormatDate(dt), std::string("2026-01-05"));
    CHECK(!vm::ParseDate("2026-02-30", dt));
    CHECK_EQ(vm::Weekday(2026, 12, 3), 4);  // 周四
    CHECK_EQ(vm::DaysInMonth(2024, 2), 29);
    CHECK_EQ(vm::FormatDate(vm::AddDays(MakeTime(2026, 12, 31), 1)), std::string("2027-01-01"));
    CHECK_EQ(vm::FormatDate(vm::AddDays(MakeTime(2026, 1, 1), -1)), std::string("2025-12-31"));
    CHECK(vm::ParseIso("2026-12-03T15:30:00", dt));
    CHECK_EQ(vm::FormatTime(dt), std::string("15:30"));
    CHECK(vm::ParseIso("2026-12-03 09:05", dt));
    CHECK_EQ(vm::FormatTime(dt), std::string("09:05"));
    CHECK_EQ(vm::FormatDate(vm::AddMonths(MakeTime(2026, 1, 31), 1)), std::string("2026-02-28"));
}

void TestRRule() {
    std::printf("[rrule]\n");
    vm::RRule rule;
    std::string error;

    CHECK(vm::ParseRRule("FREQ=DAILY;INTERVAL=2", rule, error));
    CHECK_EQ((int)rule.freq, (int)vm::RRule::kDaily);
    CHECK_EQ(rule.interval, 2);

    vm::OccurrenceIterator daily(rule, MakeTime(2026, 12, 1, 8, 0));
    std::vector<std::string> dates;
    for (int i = 0; i < 3; ++i) {
        vm::DateTime out;
        CHECK(daily.Next(out));
        dates.push_back(vm::FormatDate(out) + " " + vm::FormatTime(out));
    }
    CHECK_EQ(dates[0], std::string("2026-12-01 08:00"));
    CHECK_EQ(dates[1], std::string("2026-12-03 08:00"));
    CHECK_EQ(dates[2], std::string("2026-12-05 08:00"));

    CHECK(vm::ParseRRule("FREQ=WEEKLY;BYDAY=MO,WE,FR", rule, error));
    vm::OccurrenceIterator weekly(rule, MakeTime(2026, 12, 2, 9, 0));  // 周三
    std::vector<std::string> week_dates;
    for (int i = 0; i < 4; ++i) {
        vm::DateTime out;
        CHECK(weekly.Next(out));
        week_dates.push_back(vm::FormatDate(out));
    }
    CHECK_EQ(week_dates[0], std::string("2026-12-02"));
    CHECK_EQ(week_dates[1], std::string("2026-12-04"));
    CHECK_EQ(week_dates[2], std::string("2026-12-07"));
    CHECK_EQ(week_dates[3], std::string("2026-12-09"));

    CHECK(vm::ParseRRule("FREQ=WEEKLY;INTERVAL=2;BYDAY=WE", rule, error));
    vm::OccurrenceIterator biweekly(rule, MakeTime(2026, 12, 2));
    std::vector<std::string> biweekly_dates;
    for (int i = 0; i < 3; ++i) {
        vm::DateTime out;
        CHECK(biweekly.Next(out));
        biweekly_dates.push_back(vm::FormatDate(out));
    }
    CHECK_EQ(biweekly_dates[0], std::string("2026-12-02"));
    CHECK_EQ(biweekly_dates[1], std::string("2026-12-16"));
    CHECK_EQ(biweekly_dates[2], std::string("2026-12-30"));

    CHECK(vm::ParseRRule("FREQ=MONTHLY;BYMONTHDAY=-1", rule, error));
    vm::OccurrenceIterator last_day(rule, MakeTime(2026, 1, 31));
    vm::DateTime out;
    CHECK(last_day.Next(out));
    CHECK_EQ(vm::FormatDate(out), std::string("2026-01-31"));
    CHECK(last_day.Next(out));
    CHECK_EQ(vm::FormatDate(out), std::string("2026-02-28"));
    CHECK(last_day.Next(out));
    CHECK_EQ(vm::FormatDate(out), std::string("2026-03-31"));

    CHECK(vm::ParseRRule("FREQ=MONTHLY;BYMONTHDAY=31", rule, error));
    vm::OccurrenceIterator day31(rule, MakeTime(2026, 1, 31));
    CHECK(day31.Next(out));
    CHECK_EQ(vm::FormatDate(out), std::string("2026-01-31"));
    CHECK(day31.Next(out));
    CHECK_EQ(vm::FormatDate(out), std::string("2026-03-31"));

    CHECK(vm::ParseRRule("FREQ=YEARLY;BYMONTH=1;BYMONTHDAY=1", rule, error));
    vm::OccurrenceIterator yearly(rule, MakeTime(2026, 1, 1));
    CHECK(yearly.Next(out));
    CHECK_EQ(vm::FormatDate(out), std::string("2026-01-01"));
    CHECK(yearly.Next(out));
    CHECK_EQ(vm::FormatDate(out), std::string("2027-01-01"));

    CHECK(vm::ParseRRule("FREQ=WEEKLY;BYDAY=WE;COUNT=2", rule, error));
    vm::OccurrenceIterator counted(rule, MakeTime(2026, 12, 2));
    CHECK(counted.Next(out));
    CHECK(counted.Next(out));
    CHECK(!counted.Next(out));

    CHECK(vm::ParseRRule("FREQ=DAILY;UNTIL=20261205T000000Z", rule, error));
    vm::OccurrenceIterator until(rule, MakeTime(2026, 12, 1));
    int count = 0;
    while (until.Next(out)) {
        ++count;
    }
    CHECK_EQ(count, 5);

    CHECK(!vm::ParseRRule("BYDAY=MO", rule, error));
    CHECK(!vm::ParseRRule("FREQ=SOMETIMES", rule, error));

    // 最后一天晚间的发生时间不能被日期上界漏掉
    CHECK(vm::ParseRRule("FREQ=WEEKLY;BYDAY=FR", rule, error));
    vm::OccurrenceIterator friday(rule, MakeTime(2026, 12, 4, 19, 0));
    auto same_day = friday.Between(MakeTime(2026, 12, 4), MakeTime(2026, 12, 4));
    CHECK_EQ(same_day.size(), (size_t)1);
    CHECK_EQ(vm::FormatTime(same_day[0]), std::string("19:00"));
}

void TestTodo(vm::MemoryStorage& storage, FixedClock& clock) {
    std::printf("[todo]\n");
    vm::TodoManager todos(storage, clock, "/sdcard");
    std::string error;
    CHECK(todos.Init(error));

    // 一次性、带时间
    vm::TodoDraft draft;
    draft.title = "开会";
    draft.due_date = "2026-12-03";
    draft.due_time = "15:00";
    draft.priority = "high";
    draft.tags = "工作,重要";
    vm::Todo created;
    CHECK(todos.Create(draft, created, error));
    CHECK(!created.id.empty());
    CHECK_EQ(created.status, std::string("pending"));

    // 全天待办
    vm::TodoDraft all_day;
    all_day.title = "买药";
    all_day.due_date = "2026-12-03";
    vm::Todo all_day_todo;
    CHECK(todos.Create(all_day, all_day_todo, error));
    CHECK(!all_day_todo.has_time);

    vm::TodoQuery query;
    query.date = "2026-12-03";
    query.status = "all";
    std::vector<vm::Todo> items;
    CHECK(todos.List(query, items, error));
    CHECK_EQ(items.size(), (size_t)2);
    CHECK_EQ(items[0].title, std::string("买药"));  // 全天排前面

    // 按标签筛选
    vm::TodoQuery tagged;
    tagged.date = "2026-12-03";
    tagged.status = "all";
    tagged.tag = "工作";
    CHECK(todos.List(tagged, items, error));
    CHECK_EQ(items.size(), (size_t)1);

    // 完成
    vm::Todo completed;
    CHECK(todos.SetCompleted(created.id, true, completed, error));
    CHECK_EQ(completed.status, std::string("completed"));
    CHECK(!completed.completed_at.empty());
    CHECK(todos.SetCompleted(created.id, false, completed, error));
    CHECK_EQ(completed.status, std::string("pending"));

    // 修改
    vm::TodoDraft patch;
    patch.title = "项目会议";
    patch.due_time = "16:30";
    vm::Todo updated;
    CHECK(todos.Update(created.id, patch, updated, error));
    CHECK_EQ(updated.title, std::string("项目会议"));
    CHECK_EQ(vm::FormatTime([&] {
        vm::DateTime dt;
        vm::ParseIso(updated.dtstart, dt);
        return dt;
    }()), std::string("16:30"));

    // 跨月存储
    vm::TodoDraft january;
    january.title = "元旦计划";
    january.due_date = "2027-01-01";
    vm::Todo jan_todo;
    CHECK(todos.Create(january, jan_todo, error));
    CHECK(storage.Exists("/sdcard/data/todos/2026-12.json"));
    CHECK(storage.Exists("/sdcard/data/todos/2027-01.json"));

    // 查询跨月范围
    vm::TodoQuery range;
    range.date = "2026-12-30";
    range.range = "week";
    range.status = "all";
    CHECK(todos.List(range, items, error));
    CHECK_EQ(items.size(), (size_t)1);
    CHECK_EQ(items[0].title, std::string("元旦计划"));

    // 删除
    CHECK(todos.Delete(created.id, error));
    CHECK(!todos.Get(created.id, updated, error));
    CHECK(todos.Get(all_day_todo.id, updated, error));

    // 日历
    std::string calendar;
    CHECK(todos.Calendar("2026-12", calendar, error));
    CHECK(calendar.find("\"total\":1") != std::string::npos);

    // 重新加载（持久化）
    vm::TodoManager reloaded(storage, clock, "/sdcard");
    CHECK(reloaded.Init(error));
    CHECK(reloaded.Get(all_day_todo.id, updated, error));
    CHECK_EQ(updated.title, std::string("买药"));
}

void TestRecurring(vm::MemoryStorage& storage, FixedClock& clock) {
    std::printf("[recurring]\n");
    storage.Reset();
    vm::TodoManager todos(storage, clock, "/sdcard");
    std::string error;

    vm::TodoDraft draft;
    draft.title = "健身";
    draft.due_date = "2026-12-02";
    draft.due_time = "19:00";
    draft.rrule = "FREQ=WEEKLY;BYDAY=WE,FR";
    vm::Todo series;
    CHECK(todos.Create(draft, series, error));
    CHECK_EQ(series.id[0], 'r');

    clock.Set(MakeTime(2026, 12, 2, 10, 0));
    vm::TodoQuery query;
    query.date = "2026-12-02";
    query.range = "week";
    query.status = "all";
    std::vector<vm::Todo> items;
    CHECK(todos.List(query, items, error));
    CHECK_EQ(items.size(), (size_t)2);
    CHECK(items[0].is_instance);
    CHECK_EQ(items[0].occurrence_date, std::string("2026-12-02"));
    CHECK_EQ(items[1].occurrence_date, std::string("2026-12-04"));

    // 单日查询也要覆盖当天晚间的实例
    vm::TodoQuery friday;
    friday.date = "2026-12-04";
    friday.status = "all";
    CHECK(todos.List(friday, items, error));
    CHECK_EQ(items.size(), (size_t)1);
    CHECK_EQ(items[0].occurrence_date, std::string("2026-12-04"));

    // 重新取本周列表，准备完成第一个实例
    CHECK(todos.List(query, items, error));
    CHECK_EQ(items.size(), (size_t)2);

    // 完成第一个实例
    vm::Todo done;
    CHECK(todos.SetCompleted(items[0].instance_id, true, done, error));
    CHECK_EQ(done.status, std::string("completed"));
    CHECK(todos.List(query, items, error));
    CHECK_EQ(items[0].status, std::string("completed"));
    CHECK_EQ(items[1].status, std::string("pending"));

    // 删除第二个实例
    CHECK(todos.Delete(items[1].instance_id, error));
    CHECK(todos.List(query, items, error));
    CHECK_EQ(items.size(), (size_t)1);

    // 不该影响其他周
    vm::TodoQuery next_week;
    next_week.date = "2026-12-09";
    next_week.range = "week";
    next_week.status = "all";
    CHECK(todos.List(next_week, items, error));
    CHECK_EQ(items.size(), (size_t)2);

    // 修改系列
    vm::TodoDraft patch;
    patch.title = "去健身房";
    vm::Todo updated;
    CHECK(todos.Update(series.id, patch, updated, error));
    CHECK_EQ(updated.title, std::string("去健身房"));

    // 完成整个系列后，剩余实例仍可见但状态为 completed（12-04 已被删除）
    CHECK(todos.SetCompleted(series.id, true, updated, error));
    CHECK(todos.List(query, items, error));
    CHECK_EQ(items.size(), (size_t)1);
    CHECK_EQ(items[0].status, std::string("completed"));
}

void TestIdea(vm::MemoryStorage& storage, FixedClock& clock) {
    std::printf("[idea]\n");
    vm::TodoManager todos(storage, clock, "/sdcard");
    vm::IdeaManager ideas(storage, clock, "/sdcard");
    std::string error;
    CHECK(ideas.Init(error));

    vm::Idea idea;
    CHECK(ideas.Create("想学吉他", "想学习的技能", "音乐", idea, error));
    CHECK_EQ(idea.status, std::string("active"));

    std::vector<vm::Idea> items;
    CHECK(ideas.List("", "active", 10, items, error));
    CHECK_EQ(items.size(), (size_t)1);

    vm::TodoDraft schedule;
    schedule.due_date = "2026-12-10";
    schedule.due_time = "18:00";
    vm::Todo todo;
    CHECK(ideas.Convert(idea.id, schedule, todos, todo, error));
    CHECK_EQ(todo.original_idea_id, idea.id);
    CHECK_EQ(todo.source, std::string("idea"));

    CHECK(ideas.Get(idea.id, idea, error));
    CHECK_EQ(idea.status, std::string("converted"));
    CHECK_EQ(idea.converted_todo_id, todo.id);

    // 重复转换失败
    CHECK(!ideas.Convert(idea.id, schedule, todos, todo, error));

    CHECK(ideas.Delete(idea.id, error));
    CHECK(!ideas.Get(idea.id, idea, error));
}

void TestKnowledge(vm::MemoryStorage& storage, FixedClock& clock) {
    std::printf("[knowledge]\n");
    vm::KnowledgeManager knowledge(storage, clock, "/sdcard");
    std::string error;
    CHECK(knowledge.Init(error));

    vm::KnowledgeDraft draft;
    draft.title = "张三的饮食喜好";
    draft.content = "张三不吃香菜，喜欢川菜";
    draft.category = "person";
    draft.keywords = "张三,香菜,饮食";
    draft.tags = "朋友";
    draft.importance = 5;
    vm::Knowledge item;
    CHECK(knowledge.Create(draft, item, error));

    vm::KnowledgeDraft recipe;
    recipe.title = "番茄炒蛋";
    recipe.content = "先炒蛋，再放番茄";
    recipe.category = "recipe";
    recipe.keywords = "番茄,鸡蛋,菜谱";
    vm::Knowledge recipe_item;
    CHECK(knowledge.Create(recipe, recipe_item, error));

    std::vector<vm::Knowledge> hits;
    CHECK(knowledge.Search("张三 香菜", "", 5, hits, error));
    CHECK_EQ(hits.size(), (size_t)1);
    CHECK_EQ(hits[0].id, item.id);
    CHECK(hits[0].score >= 120);

    CHECK(knowledge.Search("番茄", "", 5, hits, error));
    CHECK_EQ(hits.size(), (size_t)1);
    CHECK_EQ(hits[0].id, recipe_item.id);

    CHECK(knowledge.Search("不存在的东西", "", 5, hits, error));
    CHECK_EQ(hits.size(), (size_t)0);

    CHECK(knowledge.Search("张三", "recipe", 5, hits, error));
    CHECK_EQ(hits.size(), (size_t)0);

    // 更新
    vm::KnowledgeDraft patch;
    patch.content = "张三不吃香菜，喜欢川菜和火锅";
    CHECK(knowledge.Update(item.id, patch, item, error));
    CHECK(item.content.find("火锅") != std::string::npos);

    CHECK_EQ(knowledge.Count(), 2);
    CHECK(knowledge.Delete(recipe_item.id, error));
    CHECK_EQ(knowledge.Count(), 1);
}

void TestService(vm::MemoryStorage& storage, FixedClock& clock) {
    std::printf("[service]\n");
    storage.Reset();
    clock.Set(MakeTime(2026, 12, 3, 10, 30));
    vm::Service service(storage, clock, "/sdcard");
    std::string error;
    CHECK(service.Init(error));

    vm::TodoDraft draft;
    draft.title = "晨会";
    draft.due_date = "2026-12-03";
    draft.due_time = "09:00";
    vm::Todo todo;
    CHECK(service.todos().Create(draft, todo, error));

    vm::Idea idea;
    CHECK(service.ideas().Create("想去看海", "想去", "", idea, error));

    std::string summary = service.SummaryJson("2026-12-03", error);
    CHECK(summary.find("\"pending\":1") != std::string::npos);
    CHECK(summary.find("\"active_ideas\":1") != std::string::npos);

    std::string card = service.StatusCardText("2026-12-03");
    CHECK(card.find("晨会") != std::string::npos);
    CHECK(card.find("今日待办 1") != std::string::npos);

    CHECK(service.Backup(error));
    CHECK(storage.Exists("/sdcard/backup/20261203-103000/2026-12.json"));
}

}  // namespace

int main() {
    vm::MemoryStorage storage;
    FixedClock clock(MakeTime(2026, 12, 3, 10, 30));
    vm::SetRandomSeed(12345);

    TestTime();
    TestRRule();
    TestTodo(storage, clock);
    TestRecurring(storage, clock);
    TestIdea(storage, clock);
    TestKnowledge(storage, clock);
    TestService(storage, clock);

    std::printf("\n%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
