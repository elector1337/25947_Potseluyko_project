#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace finance {

using Kopecks = std::int64_t;
using ExpenseId = std::int64_t;
inline constexpr Kopecks maxExpense = 99'999'999'999;

Kopecks parseAmount(std::string_view input);
std::string formatAmount(Kopecks amount);

class Date {
public:
    static Date parse(std::string_view input);
    const std::string& iso() const;
    std::string month() const;

private:
    // создать дату из строки можно через parse, который проверяет календарь
    explicit Date(std::string iso);
    std::string iso_;
};

// числовые коды категорий сохраняются в базе, поэтому порядок элементов важен
enum class Category { Groceries = 1, Transport, Housing, Health, Leisure, Shopping, Education, Other };
inline constexpr std::array<Category, 8> categories{
    Category::Groceries, Category::Transport, Category::Housing, Category::Health,
    Category::Leisure, Category::Shopping, Category::Education, Category::Other
};

Category categoryFromNumber(int number);
std::string_view categoryName(Category category);

class Expense {
public:
    Expense(Date date, Category category, Kopecks amount, std::string note);

    const Date& date() const;
    Category category() const;
    Kopecks amount() const;
    const std::string& note() const;

private:
    // дата хранится по значению и живёт столько же, сколько сам расход
    Date date_;
    Category category_;
    Kopecks amount_;
    std::string note_;
};

// запись журнала дополняет расход номером и версией из базы
struct Entry {
    ExpenseId id;
    Expense expense;
    std::int64_t version = 0;
};

// пустое поле означает, что соответствующее условие отбора пропускается
class Filter {
public:
    Filter(std::optional<Date> from = {}, std::optional<Date> to = {},
           std::optional<Category> category = {});

    const std::optional<Date>& from() const;
    const std::optional<Date>& to() const;
    std::optional<Category> category() const;

private:
    std::optional<Date> from_;
    std::optional<Date> to_;
    std::optional<Category> category_;
};

// меню работает с этим интерфейсом и получает доступ к операциям хранилища
class ExpenseRepository {
public:
    // при удалении через указатель на интерфейс сначала разрушается объект наследника
    virtual ~ExpenseRepository() = default;
    virtual ExpenseId add(const Expense& expense) = 0;
    virtual std::optional<Entry> find(ExpenseId id) const = 0;
    virtual std::vector<Entry> list(const Filter& filter) const = 0;
    virtual bool update(const Entry& previous, const Expense& expense) = 0;
    virtual bool remove(const Entry& previous) = 0;
};

struct Totals {
    Kopecks amount = 0;
    std::size_t count = 0;
};

struct ReportRow {
    std::string label;
    Totals totals;
};

// общий итог относится ко всей выборке, а строки содержат итоги по группам
struct ReportData {
    Totals total;
    std::vector<ReportRow> rows;
};

class Report {
public:
    virtual ~Report() = default;
    virtual std::string_view title() const = 0;
    // общий алгоритм расчёта вызывает виртуальные методы группировки и сортировки
    ReportData calculate(const std::vector<Entry>& entries) const;

private:
    virtual std::string group(const Expense& expense) const = 0;
    virtual void order(std::vector<ReportRow>& rows) const;
};

class CategoryReport final : public Report {
public:
    std::string_view title() const override;

private:
    std::string group(const Expense& expense) const override;
    void order(std::vector<ReportRow>& rows) const override;
};

class MonthlyReport final : public Report {
public:
    std::string_view title() const override;

private:
    std::string group(const Expense& expense) const override;
};

}
