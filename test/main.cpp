#include "../CSVparser.hpp"
#include <iostream>

int main(){
    CSV::CSVReader csv("data.csv");

    CSV::CSVRow row = csv.getRow(1);
    std::cout << "id: " << row.get<int>("id") << "\n";
    std::cout << "name: " << row.get<std::string>("name") << "\n";
    std::cout << "age: " << row.get<float>("age") << "\n";

    std::cout << '[' << row[0] << "] [" << row[1] << "] [" << row[2] << ']';
}