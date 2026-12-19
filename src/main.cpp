#include "finance.hpp"
#include "sqlite_repository.hpp"

#include <charconv>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {

using namespace finance;

struct EndOfInput {};

ExpenseId positiveId(std::string_view input) {
    ExpenseId value = 0;
    const auto parsed = std::from_chars(input.data(), input.data() + input.size(), value);
    // проверяем остаток строки, чтобы ввод вроде 12abc не прошёл как номер 12
    if (parsed.ec != std::errc{} || parsed.ptr != input.data() + input.size() || value <= 0) {
        throw std::invalid_argument("Введите целое положительное число.");
    }
    return value;
}

Category parseCategory(std::string_view input) {
    if (input.size() != 1 || input.front() < '1' || input.front() > '8') {
        throw std::invalid_argument("Выберите номер категории от 1 до 8.");
    }
    return categoryFromNumber(input.front() - '0');
}

void printExpense(const Entry& entry) {
    const auto& expense = entry.expense;
    std::cout << "  #" << entry.id << "  " << expense.date().iso() << "  "
              << formatAmount(expense.amount()) << "  ·  " << categoryName(expense.category()) << '\n';
    if (!expense.note().empty()) {
        std::cout << "      " << expense.note() << '\n';
    }
}

class Console {
public:
    explicit Console(ExpenseRepository& repository) : repository_(repository) {}

    void run(bool demo) {
        std::cout << "ЛИЧНЫЕ ФИНАНСЫ\nУчёт и анализ расходов\n";
        if (demo) {
            std::cout << "Демонстрационная база · октябрь и ноябрь 2026 года\n"
                      << "Изменения действуют до выхода из программы.\n";
        }

        try {
            menu();
        } catch (const EndOfInput&) {
            std::cout << '\n';
        }
    }

private:
    void menu() {
        while (true) {
            std::cout << "\n────────────────────────────────────────\n"
                      << "1  Добавить расход     4  Удалить расход\n"
                      << "2  Журнал расходов    5  Отчёт по категориям\n"
                      << "3  Изменить расход     6  Отчёт по месяцам\n"
                      << "0  Выйти\n";
            try {
                const auto choice = ask("Действие");
                if (choice == "0") {
                    return;
                }
                if (choice == "1") {
                    add();
                } else if (choice == "2") {
                    list();
                } else if (choice == "3") {
                    edit();
                } else if (choice == "4") {
                    remove();
                } else if (choice == "5") {
                    report(CategoryReport{});
                } else if (choice == "6") {
                    report(MonthlyReport{});
                } else {
                    std::cout << "Выберите пункт от 0 до 6.\n";
                }
            } catch (const std::invalid_argument& error) {
                std::cout << error.what() << '\n';
            } catch (const std::runtime_error& error) {
                std::cout << "Ошибка: " << error.what() << '\n';
            }
        }
    }

    static std::string ask(std::string_view prompt) {
        // сразу выводим приглашение к вводу, даже если в конце нет перевода строки
        std::cout << prompt << " > " << std::flush;
        std::string input;
        if (!std::getline(std::cin, input)) {
            // конец ввода завершает работу даже посреди заполнения полей
            throw EndOfInput{};
        }
        // убираем пробелы по краям, чтобы ввод из одних пробелов считался пустым
        const auto start = input.find_first_not_of(" \t\r");
        if (start == std::string::npos) {
            return {};
        }
        return input.substr(start, input.find_last_not_of(" \t\r") - start + 1);
    }

    // при ошибке проверки снова запрашиваем то же поле
    template <typename Parse>
    static auto read(std::string_view prompt, Parse parse) {
        while (true) {
            try {
                return parse(ask(prompt));
            } catch (const std::invalid_argument& error) {
                std::cout << error.what() << '\n';
            }
        }
    }

    static void printCategories() {
        for (const auto category : categories) {
            std::cout << "  " << static_cast<int>(category) << "  " << categoryName(category) << '\n';
        }
    }

    // при редактировании пустой ввод сохраняет прежнее значение
    static Date readDate(const Expense* current) {
        while (true) {
            const auto value = ask("Дата (ГГГГ-ММ-ДД)");
            if (current && value.empty()) {
                return current->date();
            }
            try {
                return Date::parse(value);
            } catch (const std::invalid_argument& error) {
                std::cout << error.what() << '\n';
            }
        }
    }

    static Kopecks readAmount(const Expense* current) {
        while (true) {
            const auto value = ask("Сумма в рублях");
            if (current && value.empty()) {
                return current->amount();
            }
            try {
                return parseAmount(value);
            } catch (const std::invalid_argument& error) {
                std::cout << error.what() << '\n';
            }
        }
    }

    static Category readCategory(const Expense* current) {
        printCategories();
        while (true) {
            const auto value = ask("Категория");
            if (current && value.empty()) {
                return current->category();
            }
            try {
                return parseCategory(value);
            } catch (const std::invalid_argument& error) {
                std::cout << error.what() << '\n';
            }
        }
    }

    static Expense readExpense(const Expense* current = nullptr) {
        if (current) {
            std::cout << "Пустая строка сохраняет текущее значение. Дефис очищает комментарий.\n";
        }
        const auto date = readDate(current);
        const auto amount = readAmount(current);
        const auto category = readCategory(current);
        while (true) {
            auto note = ask("Комментарий");
            if (current && note.empty()) {
                note = current->note();
            } else if (current && note == "-") {
                // дефис очищает комментарий только в режиме редактирования
                note.clear();
            }
            try {
                return Expense(date, category, amount, note);
            } catch (const std::invalid_argument& error) {
                std::cout << error.what() << '\n';
            }
        }
    }

    static std::optional<Date> optionalDate(const std::string& value) {
        if (value.empty()) {
            return std::nullopt;
        }
        return Date::parse(value);
    }

    static std::optional<Category> optionalCategory(const std::string& value) {
        if (value.empty()) {
            return std::nullopt;
        }
        return parseCategory(value);
    }

    static Filter readPeriod() {
        const auto from = read("С даты (ГГГГ-ММ-ДД)", optionalDate);
        // при ошибке периода повторно запрашиваем только конечную дату
        while (true) {
            const auto to = read("По дату (ГГГГ-ММ-ДД)", optionalDate);
            try {
                return Filter(from, to);
            } catch (const std::invalid_argument& error) {
                std::cout << error.what() << '\n';
            }
        }
    }

    static Filter readFilter() {
        std::cout << "Оставьте поле пустым, чтобы пропустить фильтр. Даты включены в период.\n";
        const auto period = readPeriod();
        printCategories();
        const auto category = read("Категория (Enter · все)", optionalCategory);
        return Filter(period.from(), period.to(), category);
    }

    void add() {
        const auto id = repository_.add(readExpense());
        std::cout << "Расход #" << id << " добавлен.\n";
    }

    void list() const {
        std::cout << "\nЖурнал расходов\n";
        const auto entries = repository_.list(readFilter());
        if (entries.empty()) {
            std::cout << "Расходов по заданным условиям нет.\n";
            return;
        }
        std::cout << "\nЗаписей: " << entries.size() << "\n";
        for (const auto& entry : entries) {
            printExpense(entry);
        }
    }

    std::optional<Entry> selectExpense() const {
        const auto id = read("Номер расхода из журнала", positiveId);
        const auto entry = repository_.find(id);
        if (entry) {
            printExpense(*entry);
        } else {
            std::cout << "Расход #" << id << " не найден.\n";
        }
        return entry;
    }

    void edit() {
        if (const auto entry = selectExpense()) {
            if (repository_.update(*entry, readExpense(&entry->expense))) {
                std::cout << "Расход #" << entry->id << " обновлён.\n";
            } else {
                std::cout << "Запись изменилась. Откройте её снова.\n";
            }
        }
    }

    static bool parseConfirmation(const std::string& value) {
        if (value != "д" && value != "н") {
            throw std::invalid_argument("Введите «д» для удаления или «н» для отмены.");
        }
        return value == "д";
    }

    void remove() {
        const auto entry = selectExpense();
        if (!entry) {
            return;
        }
        const auto confirmed = read("Удалить расход? (д/н)", parseConfirmation);
        if (!confirmed) {
            std::cout << "Удаление отменено.\n";
        } else if (repository_.remove(*entry)) {
            std::cout << "Расход #" << entry->id << " удалён.\n";
        } else {
            std::cout << "Запись изменилась. Откройте её снова.\n";
        }
    }

    void report(const Report& reportType) const {
        std::cout << '\n' << reportType.title() << '\n';
        const auto data = reportType.calculate(repository_.list(readFilter()));
        std::cout << "\nИтого: " << formatAmount(data.total.amount)
                  << "  ·  записей: " << data.total.count << '\n';
        // при пустой выборке итог равен нулю, поэтому доли считать нельзя
        if (data.rows.empty()) {
            std::cout << "Расходов по заданным условиям нет.\n";
            return;
        }
        for (const auto& row : data.rows) {
            const auto share = static_cast<long double>(row.totals.amount) / data.total.amount;
            // округляем долю отдельно для процентов и полосы из 24 символов
            const auto tenths = std::lround(share * 1000);
            const auto filled = std::lround(share * 24);
            std::cout << "\n  " << row.label << "  ·  " << formatAmount(row.totals.amount)
                      << "  ·  " << tenths / 10 << ',' << tenths % 10 << " %"
                      << "  ·  записей: " << row.totals.count << "\n  ";
            for (int position = 0; position < 24; ++position) {
                if (position < filled) {
                    std::cout << "█";
                } else {
                    std::cout << "░";
                }
            }
            std::cout << '\n';
        }
    }

    // консоль пользуется хранилищем, которое создаётся и живёт в main
    ExpenseRepository& repository_;
};

void seedDemo(ExpenseRepository& repository) {
    struct Example {
        const char* date;
        Category category;
        Kopecks amount;
        const char* note;
    };
    const Example rows[]{
        {"2026-10-01", Category::Housing, 1'850'000, "Аренда"},
        {"2026-10-04", Category::Groceries, 276'540, "Продукты на неделю"},
        {"2026-10-09", Category::Transport, 94'000, "Проезд"},
        {"2026-10-24", Category::Leisure, 158'060, "Кино и кафе"},
        {"2026-11-01", Category::Housing, 1'850'000, "Аренда"},
        {"2026-11-03", Category::Groceries, 322'055, "Продукты на неделю"},
        {"2026-11-05", Category::Transport, 112'000, "Проезд"},
        {"2026-11-09", Category::Health, 234'000, "Аптека"},
        {"2026-11-12", Category::Education, 150'000, "Книги"},
        {"2026-11-19", Category::Groceries, 189'045, "Супермаркет"},
        {"2026-11-28", Category::Leisure, 99'500, "Выставка"},
    };
    // демонстрационные записи проходят ту же проверку и сохранение, что и обычные
    for (const auto& row : rows) {
        repository.add(Expense(Date::parse(row.date), row.category, row.amount, row.note));
    }
}

void usage(std::ostream& output) {
    output << "Запуск: expenses [--demo | --data ПУТЬ | --help]\n"
           << "По умолчанию используется файл expenses.sqlite3 в текущей папке.\n"
           << "--demo  Открыть демонстрационную базу в памяти.\n"
           << "--data  Открыть или создать базу по указанному пути.\n";
}

}

int main(int argc, char* argv[]) {
    std::string_view option;
    if (argc > 1) {
        option = argv[1];
    }
    if (argc == 2 && option == "--help") {
        usage(std::cout);
        return 0;
    }
    // в числе аргументов учитывается имя программы
    const bool demo = argc == 2 && option == "--demo";
    const bool customFile = argc == 3 && option == "--data" && argv[2][0] != '\0'
                            && std::string_view(argv[2]) != ":memory:";
    if (argc != 1 && !demo && !customFile) {
        usage(std::cerr);
        return 2;
    }
    try {
        const char* databasePath = "expenses.sqlite3";
        // демонстрационная база живёт в памяти до выхода из программы
        if (demo) {
            databasePath = ":memory:";
        } else if (customFile) {
            databasePath = argv[2];
        }
        SqliteExpenseRepository repository(databasePath);
        if (demo) {
            seedDemo(repository);
        }
        Console(repository).run(demo);
    } catch (const std::exception& error) {
        std::cerr << "Ошибка: " << error.what() << '\n';
        return 1;
    }
}
