#include "finance.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <map>
#include <stdexcept>
#include <utility>

namespace finance {
namespace {

bool isDigit(char ch) {
    return ch >= '0' && ch <= '9';
}

bool isControlCharacter(unsigned char ch) {
    return ch < 32 || ch == 127;
}

bool compareAmounts(const ReportRow& first, const ReportRow& second) {
    return first.totals.amount > second.totals.amount;
}

bool digits(std::string_view text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), isDigit);
}

int datePart(std::string_view text) {
    int value = 0;
    std::from_chars(text.data(), text.data() + text.size(), value);
    return value;
}

void accumulate(Totals& totals, Kopecks amount) {
    // проверяем предел до сложения, чтобы избежать переполнения
    if (totals.amount > std::numeric_limits<Kopecks>::max() - amount) {
        throw std::overflow_error("Сумма расходов слишком велика для отчёта.");
    }
    totals.amount += amount;
    ++totals.count;
}

}

Kopecks parseAmount(std::string_view input) {
    const auto separator = input.find_first_of(".,");
    const auto rubles = input.substr(0, separator);
    std::string_view fraction;
    if (separator != input.npos) {
        fraction = input.substr(separator + 1);
    }
    if (!digits(rubles) || (separator != input.npos && (!digits(fraction) || fraction.size() > 2))) {
        throw std::invalid_argument("Введите сумму в рублях, например 1250,50.");
    }

    Kopecks whole = 0;
    const auto result = std::from_chars(rubles.data(), rubles.data() + rubles.size(), whole);
    if (result.ec != std::errc{} || whole > maxExpense / 100) {
        throw std::invalid_argument("Сумма больше 999 999 999,99 ₽.");
    }
    // разбираем рубли и копейки отдельно, чтобы считать в целых числах
    Kopecks amount = whole * 100;
    if (!fraction.empty()) {
        // одна цифра после разделителя задаёт десятки копеек
        amount += (fraction.front() - '0') * 10;
    }
    if (fraction.size() == 2) {
        amount += fraction.back() - '0';
    }
    if (amount == 0) {
        throw std::invalid_argument("Сумма должна быть больше нуля.");
    }
    return amount;
}

std::string formatAmount(Kopecks amount) {
    auto rubles = std::to_string(amount / 100);
    // отделяем тысячи пробелами справа налево
    for (std::size_t position = rubles.size(); position > 3;) {
        position -= 3;
        rubles.insert(position, " ");
    }
    auto fraction = std::to_string(amount % 100);
    if (fraction.size() == 1) {
        fraction.insert(fraction.begin(), '0');
    }
    return rubles + "," + fraction + " ₽";
}

Date::Date(std::string iso) : iso_(std::move(iso)) {}

Date Date::parse(std::string_view input) {
    if (input.size() != 10 || input[4] != '-' || input[7] != '-' ||
        !digits(input.substr(0, 4)) || !digits(input.substr(5, 2)) || !digits(input.substr(8, 2))) {
        throw std::invalid_argument("Введите дату в формате ГГГГ-ММ-ДД.");
    }

    const int year = datePart(input.substr(0, 4));
    const int month = datePart(input.substr(5, 2));
    const int day = datePart(input.substr(8, 2));
    const std::array<int, 12> days{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (year == 0 || month < 1 || month > 12) {
        throw std::invalid_argument("Такой даты в календаре нет.");
    }

    // годы, кратные 100, високосные только при делимости на 400
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    int lastDay = days[month - 1];
    if (month == 2 && leap) {
        ++lastDay;
    }
    if (day < 1 || day > lastDay) {
        throw std::invalid_argument("Такой даты в календаре нет.");
    }
    return Date(std::string(input));
}

const std::string& Date::iso() const { return iso_; }
// первые семь символов даты включают год, поэтому месяцы разных лет образуют разные группы
std::string Date::month() const { return iso_.substr(0, 7); }

Category categoryFromNumber(int number) {
    if (number < 1 || number > static_cast<int>(categories.size())) {
        throw std::invalid_argument("Такой категории нет.");
    }
    // номера категорий начинаются с единицы, а индексы массива с нуля
    return categories[number - 1];
}

std::string_view categoryName(Category category) {
    constexpr std::array<std::string_view, categories.size()> names{
        "Продукты", "Транспорт", "Жильё", "Здоровье",
        "Досуг", "Покупки", "Образование", "Прочее"
    };
    const int number = static_cast<int>(categoryFromNumber(static_cast<int>(category)));
    return names[number - 1];
}

Expense::Expense(Date date, Category category, Kopecks amount, std::string note)
    : date_(std::move(date)), category_(category), amount_(amount), note_(std::move(note)) {
    // проверяем данные до того, как объект можно использовать
    categoryFromNumber(static_cast<int>(category));
    if (amount <= 0 || amount > maxExpense) {
        throw std::invalid_argument("Допустимая сумма от 0,01 до 999 999 999,99 ₽.");
    }
    // ограничиваем длину в байтах и исключаем управляющие символы при выводе в терминал
    if (note_.size() > 512 || std::any_of(note_.begin(), note_.end(), isControlCharacter)) {
        throw std::invalid_argument("Комментарий должен занимать до 512 байт без управляющих символов.");
    }
}

const Date& Expense::date() const { return date_; }
Category Expense::category() const { return category_; }
Kopecks Expense::amount() const { return amount_; }
const std::string& Expense::note() const { return note_; }

Filter::Filter(std::optional<Date> from, std::optional<Date> to, std::optional<Category> category)
    : from_(std::move(from)), to_(std::move(to)), category_(category) {
    // в формате ГГГГ-ММ-ДД порядок строк совпадает с порядком дат
    if (from_ && to_ && from_->iso() > to_->iso()) {
        throw std::invalid_argument("Начало периода должно быть раньше окончания или совпадать с ним.");
    }
    if (category_) {
        categoryFromNumber(static_cast<int>(*category_));
    }
}

const std::optional<Date>& Filter::from() const { return from_; }
const std::optional<Date>& Filter::to() const { return to_; }
std::optional<Category> Filter::category() const { return category_; }

ReportData Report::calculate(const std::vector<Entry>& entries) const {
    ReportData report;
    // новая группа получает нулевую сумму и счётчик при первом обращении по ключу
    std::map<std::string, Totals> groups;
    for (const auto& entry : entries) {
        const auto amount = entry.expense.amount();
        accumulate(report.total, amount);
        // наследник выбирает ключ группы, а базовый класс считает итог
        accumulate(groups[group(entry.expense)], amount);
    }
    for (const auto& [label, totals] : groups) {
        report.rows.push_back({label, totals});
    }
    order(report.rows);
    return report;
}

// по умолчанию сохраняем порядок ключей, уже полученный из std::map
void Report::order(std::vector<ReportRow>&) const {}

std::string_view CategoryReport::title() const { return "Расходы по категориям"; }
std::string CategoryReport::group(const Expense& expense) const {
    return std::string(categoryName(expense.category()));
}

void CategoryReport::order(std::vector<ReportRow>& rows) const {
    // при равных суммах сохраняем порядок категорий из карты
    std::stable_sort(rows.begin(), rows.end(), compareAmounts);
}

std::string_view MonthlyReport::title() const { return "Расходы по месяцам"; }
std::string MonthlyReport::group(const Expense& expense) const { return expense.date().month(); }

}
