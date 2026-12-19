#include "finance.hpp"
#include "sqlite_repository.hpp"

#include <gtest/gtest.h>
#include <stdexcept>

namespace {

using namespace finance;

TEST(DateTest, AcceptsLeapDays) {
    EXPECT_EQ(Date::parse("2024-02-29").month(), "2024-02");
    EXPECT_EQ(Date::parse("2000-02-29").iso(), "2000-02-29");
}

TEST(DateTest, RejectsInvalidDates) {
    for (const auto* date : {"1900-02-29", "2026-04-31", "2026-2-01", "2026-01-00", "0000-01-01"}) {
        // при сбое будет видно, на какой дате упала проверка
        SCOPED_TRACE(date);
        EXPECT_THROW(Date::parse(date), std::invalid_argument);
    }
}

TEST(AmountTest, ParsesAndFormatsExactKopecks) {
    EXPECT_EQ(parseAmount("0,01") + parseAmount("0.09") + parseAmount("0,2"), 30);
    EXPECT_EQ(parseAmount("999999999.99"), maxExpense);
    EXPECT_EQ(formatAmount(maxExpense), "999 999 999,99 ₽");
}

TEST(AmountTest, RejectsInvalidAmounts) {
    for (const auto* amount : {"0", "-1", "25.", "2,555", "1e2", "1000000000", "1,20.3"}) {
        SCOPED_TRACE(amount);
        EXPECT_THROW(parseAmount(amount), std::invalid_argument);
    }
}

TEST(FilterTest, RejectsInvertedDateRange) {
    EXPECT_THROW(Filter(Date::parse("2026-11-02"), Date::parse("2026-11-01")), std::invalid_argument);
}

TEST(CategoryTest, RejectsUnknownCategory) {
    EXPECT_THROW(categoryFromNumber(9), std::invalid_argument);
}

TEST(ReportTest, ReturnsZeroTotalsForEmptySelection) {
    const auto report = MonthlyReport{}.calculate({});
    EXPECT_EQ(report.total.amount, 0);
    EXPECT_EQ(report.total.count, 0u);
    EXPECT_TRUE(report.rows.empty());
}

class ExpenseRepositoryTest : public testing::Test {
protected:
    // каждый тест получает свою базу с одинаковыми исходными расходами
    void SetUp() override {
        first = repository.add(Expense(october, Category::Groceries, 10, "Крупа"));
        second = repository.add(Expense(november, Category::Groceries, 20, "Овощи"));
        third = repository.add(Expense(november, Category::Transport, 100, "Билет 'туда'"));
    }

    SqliteExpenseRepository repository{":memory:"};
    const Date october = Date::parse("2026-10-31");
    const Date november = Date::parse("2026-11-01");
    ExpenseId first = 0;
    ExpenseId second = 0;
    ExpenseId third = 0;
};

TEST_F(ExpenseRepositoryTest, SortsByDateAndIdAndPreservesNotes) {
    const auto entries = repository.list({});
    // проверяем размер до обращения к элементам по индексу
    ASSERT_EQ(entries.size(), 3u);
    EXPECT_EQ(entries[0].id, third);
    EXPECT_EQ(entries[1].id, second);
    EXPECT_EQ(entries[2].id, first);

    const auto entry = repository.find(third);
    ASSERT_TRUE(entry.has_value());
    // апостроф в комментарии должен сохраниться как обычный символ
    EXPECT_EQ(entry->expense.note(), "Билет 'туда'");
}

TEST_F(ExpenseRepositoryTest, CombinesCategoryAndInclusiveDateFilters) {
    // одинаковые границы оставляют расходы за один календарный день
    const auto onBoundary = repository.list(Filter(october, october));
    ASSERT_EQ(onBoundary.size(), 1u);
    EXPECT_EQ(onBoundary.front().id, first);

    const auto filtered = repository.list(Filter(november, {}, Category::Groceries));
    ASSERT_EQ(filtered.size(), 1u);
    EXPECT_EQ(filtered.front().id, second);
    EXPECT_EQ(repository.list(Filter({}, october)).size(), 1u);
    EXPECT_EQ(repository.list(Filter({}, {}, Category::Transport)).size(), 1u);
}

TEST_F(ExpenseRepositoryTest, GroupsByCategoryAndSortsByAmount) {
    const auto report = CategoryReport{}.calculate(repository.list({}));
    EXPECT_EQ(report.total.amount, 130);
    EXPECT_EQ(report.total.count, 3u);
    ASSERT_EQ(report.rows.size(), 2u);
    EXPECT_EQ(report.rows[0].label, "Транспорт");
    EXPECT_EQ(report.rows[0].totals.amount, 100);
    EXPECT_EQ(report.rows[1].label, "Продукты");
    EXPECT_EQ(report.rows[1].totals.amount, 30);
    EXPECT_EQ(report.rows[1].totals.count, 2u);
}

TEST_F(ExpenseRepositoryTest, GroupsByMonthInCalendarOrder) {
    const auto report = MonthlyReport{}.calculate(repository.list({}));
    ASSERT_EQ(report.rows.size(), 2u);
    EXPECT_EQ(report.rows[0].label, "2026-10");
    EXPECT_EQ(report.rows[0].totals.amount, 10);
    EXPECT_EQ(report.rows[1].label, "2026-11");
    EXPECT_EQ(report.rows[1].totals.amount, 120);
}

TEST_F(ExpenseRepositoryTest, RejectsChangesUsingAnOldVersion) {
    const auto oldEntry = repository.find(first);
    ASSERT_TRUE(oldEntry.has_value());
    const Expense moved(november, Category::Transport, 25, "");
    ASSERT_TRUE(repository.update(*oldEntry, moved));
    // после обновления пробуем изменить и удалить запись по прежней версии
    EXPECT_FALSE(repository.update(*oldEntry, moved));
    EXPECT_FALSE(repository.remove(*oldEntry));
}

TEST_F(ExpenseRepositoryTest, RecalculatesReportsAfterUpdateAndRemoval) {
    const auto oldEntry = repository.find(first);
    ASSERT_TRUE(oldEntry.has_value());
    const Expense moved(november, Category::Transport, 25, "");
    ASSERT_TRUE(repository.update(*oldEntry, moved));
    // после переноса единственного октябрьского расхода в отчёте остаётся ноябрь
    const auto byMonth = MonthlyReport{}.calculate(repository.list({}));
    ASSERT_EQ(byMonth.rows.size(), 1u);
    EXPECT_EQ(byMonth.rows.front().label, "2026-11");
    EXPECT_EQ(byMonth.rows.front().totals.amount, 145);

    const auto updated = repository.find(first);
    ASSERT_TRUE(updated.has_value());
    ASSERT_TRUE(repository.remove(*updated));
    EXPECT_FALSE(repository.find(first).has_value());
    EXPECT_EQ(CategoryReport{}.calculate(repository.list({})).total.amount, 120);
    EXPECT_GT(repository.add(moved), third);
}

}
