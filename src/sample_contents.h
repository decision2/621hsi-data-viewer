#pragma once
#include <string>
#include <vector>

namespace hsi {
// Contents joined by tube code from the board well cards on pages 20–24
// to the earlier weighing tables. A code without an earlier Content row
// supplies no option (e.g. the check-flour and pure-talc wells).
inline const std::vector<std::wstring>& sampleContents() {
    static const std::vector<std::wstring> values={
        L"独立空白 #1",
        L"独立空白 #2",
        L"独立空白 #3",
        L"独立空白 #4",
        L"独立空白 #5",
        L"独立空白 #6",
        L"品牌真品空白",
        L"链A 0.1%",
        L"链A 0.2%",
        L"链A 0.3%",
        L"链A 0.5%",
        L"链A 1%",
        L"链A 2%",
        L"链A 3%",
        L"链B 0.5%(a)",
        L"链B 0.5%(b)",
        L"链B 0.5%(c)",
        L"链B 1%",
        L"链A 5%",
        L"链A 10%",
        L"链A 20%",
        L"链B 10%",
        L"真品空白",
        L"第二空白",
        L"测试加标 0.1%",
        L"测试加标 0.2%",
        L"测试加标 0.3%",
        L"测试加标 0.5%",
        L"测试加标 1%",
        L"测试加标 2%",
        L"测试加标 3%",
        L"特征谱 1%(a)",
        L"特征谱 1%(b)",
        L"特征谱 2%(a)",
        L"特征谱 2%(b)",
        L"测试加标 5%",
        L"测试加标 10%",
        L"测试加标 20%",
        L"特征谱 5%(a)",
        L"特征谱 5%(b)",
        L"特征谱 10%(a)",
        L"特征谱 10%(b)",
    };
    return values;
}
}
