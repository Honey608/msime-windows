#include "tests/includes/test_framework.h"
#include "cloud/translation_gloss.h"
#include "english/commit_gloss.h"

TEST_CASE(CommitSentenceCombinesConfirmedWordsAndSplitsAtPunctuation)
{
    MsimeGloss::Sentence sentence;
    REQUIRE_EQ(sentence.Append(L"我", 1, 100), L"我");
    REQUIRE_EQ(sentence.Append(L"喜欢", 1, 200), L"我喜欢");
    REQUIRE_EQ(sentence.Append(L"吃苹果。", 1, 300), L"我喜欢吃苹果。");
    REQUIRE_EQ(sentence.Append(L"你呢？", 1, 400), L"你呢？");
    REQUIRE_EQ(sentence.Append(L"明天", 1, 500), L"明天");
    REQUIRE_EQ(sentence.Append(L"见！", 1, 600), L"明天见！");
}

TEST_CASE(CommitSentenceNeverMixesEditorsOrDisallowedInput)
{
    MsimeGloss::Sentence sentence;
    REQUIRE_EQ(sentence.Append(L"窗口甲", 1, 1), L"窗口甲");
    REQUIRE_EQ(sentence.Append(L"窗口乙", 2, 2), L"窗口乙");
    REQUIRE(sentence.Append(L"密码123", 2, 3).empty());
    REQUIRE_EQ(sentence.Append(L"今天", 2, 4), L"今天");
    REQUIRE_EQ(sentence.Append(L"明天", 2, 40000), L"明天");
    const std::wstring full(MsimeGloss::kMaxSentenceChars, L'字');
    REQUIRE_EQ(sentence.Append(full, 2, 40001), full);
    REQUIRE(sentence.Append(full + L"字", 2, 40002).empty());
}

TEST_CASE(CommitSentenceAcceptsOnlyMatchingReceipts)
{
    MsimeGloss::Pending pending;
    pending.Stage(L"你好", 3, 5, 100);
    pending.punctuation = L'?';
    REQUIRE_EQ(pending.Take(3, 5, 3, 200), L"你好?");
    REQUIRE(pending.Take(3, 5, 3, 201).empty());
    pending.Stage(L"你好", 3, 5, 100);
    REQUIRE(pending.Take(3, 6, 2, 200).empty());
    pending.Stage(L"你好", 3, 5, 100);
    REQUIRE(pending.Take(3, 5, 3, 200).empty());
    pending.Stage(L"你好", 3, 5, 100);
    REQUIRE(pending.Take(3, 5, 2, 1001).empty());
}

TEST_CASE(CommitSentenceFitsWorkAreaAtCommonDisplayScales)
{
    for (int dpi : {96, 120, 144, 192})
    {
        const int width = 520 * dpi / 96;
        const int height = 100 * dpi / 96;
        const auto pos = MsimeGloss::Place(-10, 1070, width, height, 5 * dpi / 96, -1920, 0, 0, 1080);
        REQUIRE(pos.x >= -1920 && pos.x + width <= 0);
        REQUIRE(pos.y >= 0 && pos.y + height <= 1080);
    }
}

TEST_CASE(CloudTranslationFormatsGlossWithoutTruncating)
{
    REQUIRE_EQ(CloudTranslation::FormatGloss("  hello   world \n"), std::string("hello world"));
    REQUIRE(CloudTranslation::FormatGloss("   ").empty());

    std::string long_text;
    for (int i = 0; i < 30; ++i)
        long_text += "字";
    REQUIRE_EQ(CloudTranslation::FormatGloss(long_text), long_text);
    REQUIRE_EQ(CloudTranslation::Utf8Length(CloudTranslation::FormatGloss(long_text)), static_cast<size_t>(30));
}

TEST_CASE(CloudTranslationPersistPolicyRejectsUselessGloss)
{
    REQUIRE(CloudTranslation::ShouldPersistGloss("水杉", "metasequoia"));
    REQUIRE(!CloudTranslation::ShouldPersistGloss("hello", "hello"));
    REQUIRE(CloudTranslation::ShouldPersistGloss("长句", std::string(32, 'a')));
    REQUIRE(!CloudTranslation::ShouldPersistGloss("长句", std::string(33, 'a')));
    REQUIRE(!CloudTranslation::ShouldPersistGloss("a", ""));
    REQUIRE(!CloudTranslation::IsUsableSecret(""));
    REQUIRE(!CloudTranslation::IsUsableSecret("  <YOUR_OWN_TENCENT_SECRET_ID> "));
    REQUIRE(CloudTranslation::IsUsableSecret(" AKIDabc \n"));
    REQUIRE_EQ(CloudTranslation::TrimSecret(" AKIDabc \r\n"), std::string("AKIDabc"));
}

TEST_CASE(CloudTranslationFailureRetryDelayDoublesUpToEightMinutes)
{
    using std::chrono::seconds;
    REQUIRE(CloudTranslation::FailureRetryDelay(0) == seconds(0));
    REQUIRE(CloudTranslation::FailureRetryDelay(1) == seconds(15));
    REQUIRE(CloudTranslation::FailureRetryDelay(2) == seconds(30));
    REQUIRE(CloudTranslation::FailureRetryDelay(5) == seconds(240));
    REQUIRE(CloudTranslation::FailureRetryDelay(6) == seconds(480));
    REQUIRE(CloudTranslation::FailureRetryDelay(7) == seconds(480));
    REQUIRE(CloudTranslation::FailureRetryDelay(4000000000u) == seconds(480));
}

TEST_CASE(CloudTranslationOnlySendsChineseWithoutEmoji)
{
    REQUIRE(CloudTranslation::IsCloudTranslatableChinese("水杉"));
    REQUIRE(CloudTranslation::IsCloudTranslatableChinese("输入法"));
    REQUIRE(!CloudTranslation::IsCloudTranslatableChinese("hello"));
    REQUIRE(!CloudTranslation::IsCloudTranslatableChinese("😀"));
    REQUIRE(!CloudTranslation::IsCloudTranslatableChinese("笑😀"));
    REQUIRE(!CloudTranslation::IsCloudTranslatableChinese(""));
}

TEST_CASE(CloudTranslationAcceptsEnglishCandidateShapes)
{
    REQUIRE(CloudTranslation::IsCloudTranslatableEnglish("metasequoia"));
    REQUIRE(CloudTranslation::IsCloudTranslatableEnglish("Meta Sequoia"));
    REQUIRE(CloudTranslation::IsCloudTranslatableEnglish("cloud-based"));
    REQUIRE(CloudTranslation::IsCloudTranslatableEnglish("user's"));
    REQUIRE(!CloudTranslation::IsCloudTranslatableEnglish(""));
    REQUIRE(!CloudTranslation::IsCloudTranslatableEnglish("123"));
    REQUIRE(!CloudTranslation::IsCloudTranslatableEnglish("hello!"));
    REQUIRE(!CloudTranslation::IsCloudTranslatableEnglish("水杉"));
}
