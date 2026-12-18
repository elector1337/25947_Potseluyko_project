#include "finance.hpp"
#include "sqlite_repository.hpp"

#include <iostream>
#include <stdexcept>

namespace {

using namespace finance;

void check(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

template <typename Function>
void rejects(Function function, std::string_view message) {
    try {
        function();
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error(std::string(message));
}

void validationTests() {
    check(Date::parse("2024-02-29").month() == "2024-02", "Високосный день");
    check(Date::parse("2000-02-29").iso() == "2000-02-29", "Правило для года, кратного 400");
    for (const auto* date : {"1900-02-29", "2026-04-31", "2026-2-01", "2026-01-00", "0000-01-01"}) {
        rejects([date] { Date::parse(date); }, date);
    }
    check(parseAmount("0,01") + parseAmount("0.09") + parseAmount("0,2") == 30, "Точность копеек");
    check(parseAmount("999999999.99") == maxExpense, "Предельная сумма");
    check(formatAmount(maxExpense) == "999 999 999,99 ₽", "Формат суммы");
    for (const auto* input : {"0", "-1", "25.", "2,555", "1e2", "1000000000", "1,20.3"}) {
        rejects([input] { parseAmount(input); }, input);
    }
    rejects([] { Filter(Date::parse("2026-11-02"), Date::parse("2026-11-01")); }, "Обратный интервал");
    rejects([] { categoryFromNumber(9); }, "Категория вне справочника");
}

void repositoryAndReportTests() {
    SqliteExpenseRepository repository(":memory:");
    const CategoryReport categoriesReport;
    const MonthlyReport monthlyReport;
    check(monthlyReport.calculate(repository.list({})).rows.empty(), "Пустой отчёт");

    const auto october = Date::parse("2026-10-31");
    const auto november = Date::parse("2026-11-01");
    const auto first = repository.add(Expense(october, Category::Groceries, 10, "Крупа"));
    const auto second = repository.add(Expense(november, Category::Groceries, 20, "Овощи"));
    const auto third = repository.add(Expense(november, Category::Transport, 100, "Билет 'туда'"));
    const auto entries = repository.list({});
    check(entries.size() == 3 && entries.front().id == third, "Сортировка по дате и номеру");
    check(repository.find(third)->expense.note() == "Билет 'туда'", "Сохранение комментария");
    check(repository.list(Filter(october, october)).front().id == first, "Обе границы включены");
    const auto filtered = repository.list(Filter(november, {}, Category::Groceries));
    check(filtered.size() == 1 && filtered.front().id == second, "Совместный фильтр");
    check(repository.list(Filter({}, october)).size() == 1, "Только верхняя граница");
    check(repository.list(Filter({}, {}, Category::Transport)).size() == 1, "Только категория");

    const auto byCategory = categoriesReport.calculate(entries);
    check(byCategory.total.amount == 130 && byCategory.total.count == 3, "Общий итог и число записей");
    check(byCategory.rows.size() == 2 && byCategory.rows.front().label == "Транспорт",
          "Сортировка категорий по сумме");
    check(byCategory.rows.back().totals.amount == 30 && byCategory.rows.back().totals.count == 2,
          "Группировка по категории");
    const auto byMonth = monthlyReport.calculate(entries);
    check(byMonth.rows.size() == 2 && byMonth.rows[0].label == "2026-10" &&
          byMonth.rows[0].totals.amount == 10 && byMonth.rows[1].totals.amount == 120,
          "Группировка по месяцам и сортировка по времени");

    const auto oldEntry = *repository.find(first);
    const Expense moved(november, Category::Transport, 25, "");
    check(repository.update(oldEntry, moved), "Изменение существующей записи");
    check(!repository.update(oldEntry, moved) && !repository.remove(oldEntry), "Защита от устаревших изменений");
    check(monthlyReport.calculate(repository.list({})).rows.size() == 1, "Пересчёт после изменения месяца");
    check(repository.remove(*repository.find(first)) && !repository.find(first), "Удаление записи");
    check(categoriesReport.calculate(repository.list({})).total.amount == 120, "Пересчёт после удаления");
    check(repository.add(moved) > third, "Уникальность номера после удаления");
}

} // namespace

int main() {
    try {
        validationTests();
        repositoryAndReportTests();
        std::cout << "Проверки модели, хранилища и отчётов пройдены.\n";
    } catch (const std::exception& error) {
        std::cerr << "Проверка не пройдена: " << error.what() << '\n';
        return 1;
    }
}
