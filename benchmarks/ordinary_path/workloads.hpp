#pragma once

#include <string>
#include <vector>

namespace research {
struct Workload {
    std::string id;
    std::string text;
    std::string dictionary_kind = {};
    int dictionary_size = 0;
};

// Independently authored on 2026-12-04; not extracted from the quality oracle.
inline std::vector<Workload> workloads() {
    std::vector<Workload> rows = {
        {"ru_short", "Хорошо, я проверю документы и скоро вернусь."},
        {"en_short", "Sure, I will check the documents and get back to you."},
        {"ru_llm",
         "Сначала сохраните исходный файл. Затем откройте настройки приложения и "
         "выберите нужную папку. Если окно не появилось, перезапустите приложение. "
         "Ваши документы останутся на месте."},
        {"en_llm",
         "Save the original file first. Then open the application settings and choose "
         "the destination folder. If the dialog does not appear, restart the application. "
         "Your documents will remain unchanged."},
        {"ru_technical",
         "Обработчик получает неизменяемый текст и возвращает отдельный результат. "
         "Потоки не разделяют временные буферы. Ошибка проверки не должна менять "
         "исходные байты, иначе повторный запуск даст другой ответ."},
        {"en_technical",
         "The parser reads an immutable buffer and returns a separate result. "
         "Worker threads do not share temporary storage. A failed validation must "
         "leave the source bytes unchanged so a retry produces the same answer."},
        {"mixed_short", "Проверь status сервера, потом отправь краткий ответ в chat."},
        {"mixed_numbers",
         "В плане 2 задачи. The upload needs 3 seconds and 5 MB. Осталось 21 сообщение."},
        {"ru_numbers",
         "Доставка 12.06.2026 в 14:30. Цена 250 руб., масса 2 кг. В списке 22 задачи."},
        {"en_numbers",
         "Delivery on 2026-06-12 at 14:30 costs $25. The package weighs 2 kg. "
         "We received 21 requests."},
        {"ru_web",
         "Описание: https://example.org/help?v=2. Пишите support@example.org. "
         "Проверены HTTP/2, RTX 4090, C++ и v1.2.3."},
        {"en_web",
         "See https://example.org/help?v=2 or contact support@example.org. "
         "Tested with HTTP/2, RTX 4090, C++ and v1.2.3."},
        {"signed_colon", "Проверка OpenAI:−2 задачи; дальше 3 сообщения. Status:+2; done."},
        {"explicit_accents", "Дверной замо́к закрыт. Старый за́мок виден из окна. Документы готовы."},
        {"dictionary_override",
         "Сервис Nova читает документы. Ночной режим включён.",
         "override",
         2},
    };
    const std::string sentence =
        "Объясню порядок работы. Сохраните документы, проверьте настройки и дождитесь ответа. ";
    for (const int count : {1, 4, 16, 64}) {
        std::string text;
        for (int i = 0; i < count; ++i)
            text += sentence;
        rows.push_back({"length_" + std::to_string(count), std::move(text)});
    }
    for (const auto* kind : {"token", "folded", "phrase"})
        for (const int size : {0, 32, 256, 1024})
            rows.push_back({std::string("dict_") + kind + "_" + std::to_string(size),
                            "Nova checks documents. Ночной режим включён, документы готовы.",
                            kind,
                            size});
    return rows;
}
} // namespace research
