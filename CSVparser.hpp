#pragma once

#include <cstdio>
#include <string>
#include <cstring>
#include <memory>
#include <cstdint>
#include <vector>
#include <filesystem>
#include <unordered_map>
#include <string_view>
#include <optional>
#include <algorithm>

#define CSV_CPP20_OR_LATER (__cplusplus >= 202002L)

namespace CSV{

namespace error{

inline constexpr size_t MAX_LINE_LENGTH = 1 << 16;
inline constexpr size_t MAX_FILE_PATH_LENGTH = 1 << 10;

class BaseError : public std::exception {
public:
    BaseError() = delete;
    BaseError(const char* error) : 
    m_ErrorMessage(error) {}
    
    BaseError(const std::string& error) :
    m_ErrorMessage(error) {}

    virtual const char* what() const noexcept override{
        return m_ErrorMessage.c_str();
    }
protected:
    std::string m_ErrorMessage;
};

class FileOpenError : public BaseError{
public:
    FileOpenError(const char* filePath) : 
    BaseError("Failed to open file: " + std::string(filePath))
    { }
};

class LineTooLongError : public BaseError {
public:
    LineTooLongError(const uint32_t line) : 
    BaseError("[Line " + std::to_string(line) + "] Line is too long (max " + std::to_string(MAX_LINE_LENGTH) + " characters)")
    { }
};

class ReadFileError : public BaseError{
public:
    ReadFileError(const char* filePath) :
    BaseError("Failed to read from file: " + std::string(filePath))
    { }
};

class FilePathTooLongError : public BaseError{
public:
    FilePathTooLongError() : 
    BaseError("File path is too long") 
    { }
};

class NotCSVFileError : public BaseError{
public:
    NotCSVFileError() :
    BaseError("File is not a .csv format")
    { }
};

class UnclosedQuoteError : public BaseError{
public:
    UnclosedQuoteError(size_t line) :
    BaseError("Unclosed quote in line " + std::to_string(line))
    { }
};

class ColumnIndexOutOfRangeError : public BaseError{
public:
    ColumnIndexOutOfRangeError() :
    BaseError("Column index is out of range")
    { }
};

class RowIndexOutOfRangeError : public BaseError {
public:
    RowIndexOutOfRangeError() :
    BaseError("Row index is out of range")
    { }
};

class ColumnNotFoundError : public BaseError {
public:
    ColumnNotFoundError(const std::string& columnName) :
    BaseError("Column '" + columnName + "' not found")
    { }
};

class DuplicateColumnNameError : public BaseError {
public:
    DuplicateColumnNameError(const std::string& columnName) :
    BaseError(columnName)
    { }
};

class EmptyColumnNameError : public BaseError {
public:
    EmptyColumnNameError() :
    BaseError("Column name is empty")
    { }
};

class MissingHeaderError : public BaseError {
public:
    MissingHeaderError() :
    BaseError("No header")
    { }
};

class EmptyHeaderError : public BaseError {
public:
    EmptyHeaderError() :
    BaseError("Empty header")
    { }
};

} //End error

//=====================
//=====File Reader=====
//=====================
class FileReader{
public:
    //=============================
    //=====FileReader Iterator=====
    //=============================
    class Iterator{
    public:
        using value_type = std::string;
        using reference = const std::string&;
        using pointer = const std::string*;
        using difference_type = std::ptrdiff_t;
        using iterator_category = std::input_iterator_tag;

        Iterator(FileReader* fileReader = nullptr) :
        m_FileReader(fileReader)
        { 
            if(m_FileReader){
                next();
            }
        }

        bool operator!=(const Iterator& other) const noexcept { return m_FileReader != other.m_FileReader; }
        reference operator*() const noexcept { return m_CurrentLine; }
        pointer operator->() const noexcept { return &m_CurrentLine; }
        Iterator& operator++() noexcept {
            next();
            return *this;
        }

        Iterator operator++(int) noexcept {
            Iterator temp = *this;
            ++(*this);
            return temp;
        }
    private:
        bool next() noexcept{
            if(m_FileReader && !m_FileReader->readLine(m_CurrentLine)){
                m_FileReader = nullptr;
                return false;
            }
            return true;
        }

        FileReader* m_FileReader;
        std::string m_CurrentLine;
    };

    class LinesView{
    public:
        LinesView(FileReader& fileReader) :
        m_FileReader(fileReader)
        { 
            m_FileReader.reset();
        }

        Iterator begin() {
            return Iterator(&m_FileReader);
        }
        Iterator end() {
            return Iterator();
        }
    private:
        FileReader& m_FileReader;
    };

    FileReader() : 
    m_BufferSize(0), m_Pos(0), m_Len(0), m_LineNumber(0) {}
    FileReader(const char* filePath, size_t bufferSize = 4096) :
    m_BufferSize(bufferSize), m_Pos(0), m_Len(0), m_LineNumber(0)
    {
        if(!setFilePath(filePath)){
            throw error::FilePathTooLongError();
        }

        FILE* file = std::fopen(filePath, "rb");
        if(!file){
            throw error::FileOpenError(filePath);
        }
        m_File = std::unique_ptr<FILE, Deleter>(file);
        m_Buffer = std::make_unique<char[]>(m_BufferSize);
    }

    ~FileReader() = default;
    FileReader(const FileReader& other) = delete;
    FileReader& operator=(FileReader& other) = delete;

    FileReader(FileReader&& other) noexcept = default;
    FileReader& operator=(FileReader&& other) noexcept = default;

    LinesView lines(){
        return LinesView(*this);
    }
    Iterator begin() {
        reset();
        return Iterator(this);
    }
    Iterator end() {
        return Iterator(nullptr);
    }

    explicit operator bool() const noexcept {
        return m_File != nullptr;
    }

    bool eof() const noexcept{
        return std::feof(m_File.get());
    }

    bool isOpen() const noexcept {
        return m_File != nullptr;
    }

    uint32_t getCurrentLineNumber() const noexcept{
        return m_LineNumber;
    }

    const char* getFilePath() const noexcept{
        return m_FilePath;
    }

    bool skipLine() noexcept{
        std::string dummy;
        return readLine(dummy);
    }

    size_t skipLines(size_t count) noexcept{
        std::string dummy;
        size_t skipped = 0;

        for(size_t i = 0; i < count; i++){
            if(!readLine(dummy)){
                break;
            }
            skipped += 1;
        }
        return skipped;
    }

    bool reset(){
        if(!m_File) {
            return false;
        }
        std::rewind(m_File.get());
        m_Pos = 0;
        m_Len = 0;
        m_LineNumber = 0;
        return true;
    }

    bool readLine(std::string& line){
        line.clear();
        char c;
        bool hasData = false;

        while(getChar(c)){
            if(!hasData){
                m_LineNumber+=1;
                hasData = true;
            }

            if(c == '\n'){
                break;
            }

            if(c != '\r'){
                if(line.size() >= error::MAX_LINE_LENGTH){
                    throw error::LineTooLongError(m_LineNumber);
                }
                line.push_back(c);
            }
        }
        return hasData;
    }

    std::vector<std::string> readLines() {
        std::vector<std::string> lines;
        std::string line;

        while(readLine(line)){
            lines.push_back(std::move(line));
        }
        return lines;
    }

    std::vector<std::string> readLines(size_t count){
        std::vector<std::string> lines;
        lines.reserve(count);
        std::string line;

        while(readLine(line) && count > 0){
            lines.push_back(std::move(line));
            count -= 1;
        }
        return lines;
    }

    size_t readLines(std::vector<std::string>& out, size_t count){
        out.clear();
        out.reserve(count);
        std::string line;
        size_t read = 0;

        while(count-- && readLine(line)){
            out.push_back(std::move(line));
            read += 1;
        }
        return read;
    }

private:
    struct Deleter{
        void operator()(FILE* f) const {
            if(f){
                std::fclose(f);
            }
        }
    };

    bool setFilePath(const char* filePath) noexcept{
        if(!filePath){
            return false;
        }

        size_t len = std::strlen(filePath);
        if(len > error::MAX_FILE_PATH_LENGTH){
            return false;
        }

        memcpy(m_FilePath, filePath, len);
        m_FilePath[len] = '\0';
        return true;
    }

    bool getChar(char& out) noexcept{
        if(m_Pos >= m_Len){
            if(!fillBuffer()){
                return false;
            }
            m_Pos = 0;
        }
        out = m_Buffer[m_Pos++];
        return true;
    }

    bool fillBuffer(){
        if(!m_File) return false;
        m_Len = std::fread(m_Buffer.get(), sizeof(char), m_BufferSize, m_File.get());

        if(m_Len == 0 && std::ferror(m_File.get())){
            throw error::ReadFileError(m_FilePath);
        }

        return m_Len > 0;
    }

    std::unique_ptr<FILE, Deleter> m_File;
    std::unique_ptr<char[]> m_Buffer;
    size_t m_BufferSize;
    size_t m_Pos;
    size_t m_Len;
    uint32_t m_LineNumber;
    char m_FilePath[error::MAX_FILE_PATH_LENGTH + 1];
};

//====================
//=====CSV Reader=====
//====================

inline constexpr char CSV_DEFAULT_DELIMITER = ';';
inline constexpr char CSV_DEFAULT_QUOTE = '"';

inline constexpr std::string_view CSV_COMMENT_MARKERS[] = {"#", "//"};

struct CSVParserConfig {
    char delimiter = ',';
    char quoteChar = '"';
    bool hasHeader = true;

    static CSVParserConfig standard() noexcept {
        return CSVParserConfig{};
    }
};

template<typename T>
struct Converter;

template<>
struct Converter<int> {
    static int from(const std::string& s) noexcept {
        return std::stoi(s);
    }
};

template<>
struct Converter<float> {
    static float from(const std::string& s) noexcept {
        return std::stof(s);
    }
};

template<>
struct Converter<std::string> {
    static std::string from(const std::string& s) noexcept{
        return s;
    }
};

class CSVHeader{
public:
    /**
     * @brief Constructs a CSVHeader from a vector of given column names.
     * @param columnNames Vector of columns names in the order they appear in the CSV.
     *        Each column name should be unique.
     * @throws error::DuplicateColumnNameError If vector columnNames contains duplicates.
     * @throws error::EmptyColumnNameError If any of the column name if empty.
     */
    explicit CSVHeader(const std::vector<std::string>& columnNames) {
        buildMapping(columnNames);
    }
    ~CSVHeader() = default;

    //Move semantics
    CSVHeader(const CSVHeader& other) = default;
    CSVHeader(CSVHeader&& other) noexcept = default;
    CSVHeader& operator=(const CSVHeader& other) = default;
    CSVHeader& operator=(CSVHeader&& other) noexcept = default;

    /**
     * @brief Returns the number of columns.
     * @return Number of columns.
     */
    [[nodiscard]] size_t columnCount() const noexcept {
        return m_ColumnMapping.size();
    }

    /**
     * @brief Check if a column with the given name exists.
     * @param columnName Name of the column to search for.
     * @return True if the column with given name exists.
     */
    [[nodiscard]] bool hasColumn(const std::string& columnName) const noexcept {
        #if CSV_CPP20_OR_LATER
            return m_ColumnMapping.contains(columnName);
        #else
            return m_ColumnMapping.find(columnName) != m_ColumnMapping.end();
        #endif
    }

    /**
     * @brief Returns the column name at the given index.
     * @param index Zero-based index of the column.
     * @return Const reference to the column name at the specified index.
     * @throws error::ColumnIndexOutOfRangeError 
     *         If index >= number of columns
     */
    [[nodiscard]] const std::string& getColumnName(size_t index) const {
        if(index >= m_ColumnNames.size()){
            throw error::ColumnIndexOutOfRangeError();
        }
        return m_ColumnNames[index];
    }

    /**
     * @brief Returns the index of the column with the given name.
     * @param columnName Name of the column to search for.
     * @return Zero-based index of the column.
     * @throws error::ColumnNotFoundError 
     *         If no column with the given name exists.
     */
    [[nodiscard]] size_t getColumnIndex(const std::string& columnName) const {
        #if CSV_CPP20_OR_LATER
            if(m_ColumnMapping.contains(columnName)){
                return m_ColumnMapping.at(columnName);
            }else {
                throw error::ColumnNotFoundError(columnName);
            }
        #else
            auto it = m_ColumnMapping.find(columnName);
            if(it != m_ColumnMapping.end()){
                return it->second;
            }else {
                throw error::ColumnNotFoundError(columnName);
            }
        #endif 
    }

    /**
     * @brief Returns the column name at the given index.
     * @param index Zero-based index of the column.
     * @return Const reference to the column name at the specified index.
     */
    [[nodiscard]] const std::string& operator[](size_t index) const {
        return getColumnName(index);
    }

private:
    /**
     * @brief Check if the given column name is empty.
     * @param columnName Name of the column to check.
     * @return True if the column name is an empty string.
     */
    bool isEmpty(const std::string& columnName) const noexcept {
        return columnName == "";
    }

    /**
     * @brief Builds the mapping for column names to their indices.
     * @param columnNames Vector of column names to map. Names must be non-empty and unique
     * @throws error::EmptyColumnNameError If any of the column name is empty.
     * @throws error::DuplicateColumnNameError If a column name appears more than once.
     */
    void buildMapping(const std::vector<std::string>& columnNames) {
        m_ColumnMapping.clear();

        for(size_t i = 0; i < columnNames.size(); i++){
            if(isEmpty(columnNames[i])){
                throw error::EmptyColumnNameError();
            }

            auto [it, inserted] = m_ColumnMapping.emplace(columnNames[i], i);
            if(!inserted){
                throw error::DuplicateColumnNameError(it->first);
            }
        }
    }

    std::vector<std::string> m_ColumnNames;
    std::unordered_map<std::string, size_t> m_ColumnMapping;
};

class CSVLineParser {
public:
    CSVLineParser(const CSVParserConfig& config = CSVParserConfig::standard()) :
    m_Config(config)
    { }

    [[nodiscard]] std::optional<std::vector<std::string>> parse(const std::string& line, size_t lineNumber) const noexcept {
        if(isEmptyLine(line)){
            return std::nullopt;
        }

        if(isComment(line)){
            return std::nullopt;
        }

        std::vector<std::string> fields = parseData(line, lineNumber);
        return fields;
    }
private:
    std::vector<std::string> parseData(const std::string& line, size_t lineNumber) const {
        std::vector<std::string> fields;
        std::string field;
        bool inQuote = false;

        for(size_t i = 0; i < line.length(); ++i){
            char c = line[i];

            if(c == m_Config.quoteChar){
                if(inQuote && i + 1 < line.length() && line[i + 1] == m_Config.quoteChar) {
                    field += CSV_DEFAULT_QUOTE;
                    ++i;
                }else{
                    inQuote = !inQuote;
                }
            }
            else if(c == m_Config.delimiter && !inQuote){
                fields.push_back(std::move(field));
                field.clear();
            }
            else{
                field += c;
            }
        }

        fields.push_back(std::move(field));

        if(inQuote){
            throw error::UnclosedQuoteError(lineNumber);
        }

        return fields;
    }

    bool isEmptyLine(const std::string& line) const noexcept {
        return line.empty() ||
               std::all_of(line.begin(), line.end(), [](unsigned char c){
                   return std::isspace(c);
               });
    }

    bool isComment(const std::string_view& line) const noexcept {
        for(std::string_view marker : CSV_COMMENT_MARKERS){
            #if CSV_CPP20_OR_LATER
                if(line.starts_with(marker)){
                    return true;
                }
            #else
                if(line.size() >= marker.size() &&
                   line.substr(0, marker.size()) == marker) {
                    return true;
                }
            #endif
        }
        return false;
    }

    CSVParserConfig m_Config;
};

class CSVRow{
public:
    CSVRow() = default;
    CSVRow(const std::vector<std::string>& fields, const CSVHeader* header, size_t lineNumber):
    m_Fields(fields), m_Header(header), m_LineNumber(lineNumber)
    { }

    [[nodiscard]] size_t size() const noexcept {
        return m_Fields.size();
    }

    [[nodiscard]]const std::string& operator[](size_t col) const noexcept{
        return m_Fields[col];
    }

    template<typename T>
    T convert(const std::string& s) const {
        return Converter<T>::from(s);
    }

    template<typename T>
    T get(size_t index) const {
        if(index >= m_Fields.size()){
            throw error::ColumnIndexOutOfRangeError();
        }
        return convert<T>(m_Fields[index]);
    }

    template<typename T>
    T get(const std::string& columnName) const {
        size_t index = m_Header->getColumnIndex(columnName);
        return convert<T>(m_Fields[index]);
    }

private:
    const CSVHeader* m_Header;
    std::vector<std::string> m_Fields;
    size_t m_LineNumber;
};

class CSVReader{
public:
    CSVReader() = delete;
    CSVReader(const char* filePath, const CSVParserConfig& config = CSVParserConfig::standard()) :
    m_FileReader(filePath), m_Config(config)
    {
        if(!isCSVFile(filePath)){
            throw error::NotCSVFileError();
        }

        parseHeader();
        parseData();
    }

    [[nodiscard]] const CSVRow& getRow(size_t index) const{
        if(index >= m_Rows.size()){
            throw error::RowIndexOutOfRangeError();
        }
        return m_Rows[index];
    }

private:
    bool isCSVFile(const char* filePath) const noexcept {
        return std::filesystem::path(filePath).extension() == ".csv";
    }

    void parseHeader() {
        std::string line;
        std::optional<std::vector<std::string>> columnNames;

        while(m_FileReader.readLine(line)){
            columnNames = m_LineParser.parse(line, m_FileReader.getCurrentLineNumber());

            if(columnNames.has_value()){
                break;
            }
        }

        if(!columnNames.has_value()){
            throw error::MissingHeaderError();
        }
        if(columnNames->empty()){
            throw error::EmptyHeaderError();
        }

        m_Header = std::make_unique<CSVHeader>(columnNames.value());
    }

        void parseData() noexcept {
            std::string line;
            std::optional<std::vector<std::string>> fields;

            while(m_FileReader.readLine(line)){
                if(fields.has_value()){
                    fields->clear();
                }
                fields = m_LineParser.parse(line, m_FileReader.getCurrentLineNumber());

                if(!fields.has_value()){
                    continue;
                }
                
                CSVRow row(fields.value(), m_Header.get(), m_Rows.size());
                m_Rows.push_back(std::move(row));
            }
        }

    CSVParserConfig m_Config;
    std::unique_ptr<CSVHeader> m_Header;
    CSVLineParser m_LineParser;
    FileReader m_FileReader;
    std::unordered_map<std::string, size_t> m_ColumnMapping;
    std::vector<CSVRow> m_Rows;
};
}//End CSV