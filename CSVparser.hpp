#pragma once

#include <cstdio>
#include <string>
#include <cstring>
#include <memory>
#include <cstdint>
#include <vector>
#include <filesystem>
#include <unordered_map>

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

class CSVRow{
public:
    CSVRow() = default;
    CSVRow(const std::string& line, const std::unordered_map<std::string, size_t>& columnMapping, size_t lineNumber, char delimiter) :
    m_LineNumber(lineNumber), m_ColumnMapping(columnMapping)
    {
        parseLine(line, delimiter);
    }

    size_t size() const noexcept {
        return m_Fields.size();
    }

    const std::string& operator[](size_t col) const noexcept{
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
        auto it = m_ColumnMapping.find(columnName);
        if(it == m_ColumnMapping.end()){
            throw error::ColumnNotFoundError(columnName);
        }
        size_t index = it->second;
        return convert<T>(m_Fields[index]);
    }

private:
    void parseLine(const std::string& line, char delimiter) {
        std::string field;
        bool inQuote = false;

        for(size_t i = 0; i < line.length(); ++i){
            char c = line[i];

            if(c == CSV_DEFAULT_QUOTE){
                if(inQuote && i + 1 < line.length() && line[i + 1] == CSV_DEFAULT_QUOTE) {
                    field += CSV_DEFAULT_QUOTE;
                    ++i;
                }else{
                    inQuote = !inQuote;
                }
            }
            else if(c == CSV_DEFAULT_DELIMITER && !inQuote){
                m_Fields.push_back(std::move(field));
                field.clear();
            }
            else{
                field += c;
            }
        }

        m_Fields.push_back(std::move(field));

        if(inQuote){
            throw error::UnclosedQuoteError(m_LineNumber);
        }
    }

    std::vector<std::string> m_Fields;
    std::unordered_map<std::string, size_t> m_ColumnMapping;
    size_t m_LineNumber;
};

class CSVReader{
public:
    CSVReader() = delete;
    CSVReader(const char* filePath, char delimiter = CSV_DEFAULT_DELIMITER):
    m_FileReader(filePath), m_Delimiter(delimiter)
    { 
        if(!isCSVFile(filePath)){
            throw error::NotCSVFileError();
        }

        parseHeader();
        parseData();
    }

    const CSVRow& getRow(size_t index) const{
        if(index >= m_Rows.size()){
            throw error::RowIndexOutOfRangeError();
        }
        return m_Rows[index];
    }

private:
    bool isCSVFile(const char* filePath) const noexcept {
        return std::filesystem::path(filePath).extension() == ".csv";
    }

    void parseHeader() noexcept {
        std::string line;
        m_FileReader.readLine(line);

        CSVRow header = CSVRow(line, m_ColumnMapping, m_FileReader.getCurrentLineNumber(), m_Delimiter);
        m_NumberOfColumns = header.size();

        for(size_t i = 0; i < m_NumberOfColumns; i++){
            m_ColumnMapping.emplace(header[i], i);
        }
    }

    void parseData() noexcept {
        std::string line;

        while(m_FileReader.readLine(line)){
            m_Rows.push_back(CSVRow(line, m_ColumnMapping, m_FileReader.getCurrentLineNumber(), m_Delimiter));
        }
    }

    FileReader m_FileReader;
    char m_Delimiter;
    std::unordered_map<std::string, size_t> m_ColumnMapping;
    std::vector<CSVRow> m_Rows;
    uint32_t m_NumberOfColumns;
};
}//End CSV