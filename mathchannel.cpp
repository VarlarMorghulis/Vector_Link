#include "mathchannel.h"
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

void WaveSelection::addSource(quint16 id)
{
    if (!ids.contains(id))
        ids.append(id);
}

bool WaveSelection::addFormula(const MathChannel &item, const QVector<quint16> &available, int limit)
{
    if (!item.enabled)
        return false;
    const auto before = ids.size();
    for (auto id : item.program.inputs()) {
        if (!available.contains(id) || (!ids.contains(id) && ids.size() >= limit)) {
            ids.resize(before);
            return false;
        }
        addSource(id);
    }
    active.append(item.key);
    return true;
}

bool MathExpression::compile(const QString &source, const QHash<QString, quint16> &variables, QString *error)
{
    MathExpression out;
    QString s = source.trimmed().toLower();
    s.replace(QChar(0xd7), '*').replace(QChar(0xf7), '/').replace(QChar(0x2212), '-');
    int pos = 0;
    auto fail = [&](const QString &reason) {
        if (error)
            *error = QStringLiteral("%1 (第 %2 个字符)").arg(reason).arg(pos + 1);
        return false;
    };
    if (s.isEmpty() || s.size() > 512)
        return fail(QStringLiteral("表达式长度应为 1–512"));
    auto skip = [&] {
        while (pos < s.size() && s[pos].isSpace())
            ++pos;
    };
    auto eat = [&](QChar ch) {
        skip();
        if (pos >= s.size() || s[pos] != ch)
            return false;
        ++pos;
        return true;
    };
    const QHash<QString, Op> functions = { { "sqrt", Sqrt }, { "abs", Abs }, { "sin", Sin }, { "cos", Cos },
        { "min", Min }, { "max", Max } };
    static const QRegularExpression token(QStringLiteral(
        R"rx(\G(?:\[(?<var>[^\]]+)\]|(?<word>[a-z_][a-z_0-9]*)|(?<num>(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?)))rx"));
    std::function<bool(int, int)> parse = [&](int precedence, int depth) -> bool {
        if (depth > 32)
            return fail(QStringLiteral("表达式嵌套过深"));
        if (eat('-')) {
            if (!parse(3, depth + 1))
                return false;
            out.m_code.append({ Negate, 0 });
        } else if (eat('+')) {
            if (!parse(3, depth + 1))
                return false;
        } else if (eat('(')) {
            if (!parse(1, depth + 1))
                return false;
            if (!eat(')'))
                return fail(QStringLiteral("缺少右括号"));
        } else {
            skip();
            auto m = token.match(s, pos);
            if (!m.hasMatch())
                return fail(QStringLiteral("需要变量、数字或函数"));
            pos = m.capturedEnd();
            const auto word = m.captured("word");
            if (functions.contains(word)) {
                Op op = functions.value(word);
                if (!eat('('))
                    return fail(QStringLiteral("函数需要左括号"));
                if (!parse(1, depth + 1))
                    return false;
                if (op == Min || op == Max) {
                    if (!eat(','))
                        return fail(QStringLiteral("需要两个参数"));
                    if (!parse(1, depth + 1))
                        return false;
                }
                if (!eat(')'))
                    return fail(QStringLiteral("函数参数或括号错误"));
                out.m_code.append({ op, 0 });
            } else if (word == "pi" || !m.captured("num").isEmpty()) {
                const double v = word == "pi" ? std::acos(-1.0) : m.captured("num").toDouble();
                if (!std::isfinite(v))
                    return fail(QStringLiteral("常数越界"));
                out.m_code.append({ Literal, v });
            } else {
                const auto name = word.isEmpty() ? m.captured("var") : word;
                if (!variables.contains(name))
                    return fail(QStringLiteral("未知变量 %1").arg(name));
                auto id = variables.value(name);
                if (!out.m_inputs.contains(id))
                    out.m_inputs.append(id);
                out.m_code.append({ Input, double(out.m_inputs.indexOf(id)) });
            }
        }
        for (;;) {
            skip();
            if (pos == s.size())
                break;
            int i = QStringLiteral("+-*/^").indexOf(s[pos]);
            if (i < 0 || 1 + i / 2 < precedence)
                break;
            ++pos;
            // Exponentiation is right associative.
            if (!parse(i == 4 ? 3 : 2 + i / 2, depth + 1))
                return false;
            out.m_code.append({ Op(int(Plus) + i), 0 });
        }
        return true;
    };
    if (!parse(1, 0))
        return false;
    if (pos != s.size())
        return fail(QStringLiteral("多余字符"));
    if (out.m_code.size() > 128)
        return fail(QStringLiteral("表达式过长"));
    if (out.m_inputs.isEmpty())
        return fail(QStringLiteral("至少选择一个采样变量"));
    *this = std::move(out);
    return true;
}

QVector<int> MathExpression::route(const QVector<quint16> &ids) const
{
    QVector<int> indices;
    for (auto id : m_inputs)
        indices.append(ids.indexOf(id));
    return indices;
}

double MathExpression::evaluate(const QVector<float> &values, quint8 mask, const QVector<int> &indices) const
{
    constexpr double invalid = std::numeric_limits<double>::quiet_NaN();
    if (indices.size() != m_inputs.size())
        return invalid;
    double stack[128];
    int n = 0;
    for (const auto &ins : m_code) {
        if (ins.op == Input) {
            const int i = indices[int(ins.value)];
            if (i < 0 || i >= values.size() || i >= 8 || !(mask & (1u << i)))
                return invalid;
            stack[n++] = values[i];
        } else if (ins.op == Literal) {
            stack[n++] = ins.value;
        } else {
            const double b = stack[n - 1];
            if (ins.op <= Power || ins.op >= Min)
                --n;
            double &a = stack[n - 1];
            switch (ins.op) {
            case Plus:
                a += b;
                break;
            case Minus:
                a -= b;
                break;
            case Multiply:
                a *= b;
                break;
            case Divide:
                if (b == 0)
                    return invalid;
                a /= b;
                break;
            case Power:
                a = std::pow(a, b);
                break;
            case Negate:
                a = -b;
                break;
            case Sqrt:
                a = std::sqrt(b);
                break;
            case Abs:
                a = std::abs(b);
                break;
            case Sin:
                a = std::sin(b);
                break;
            case Cos:
                a = std::cos(b);
                break;
            case Min:
                a = std::min(a, b);
                break;
            case Max:
                a = std::max(a, b);
                break;
            default:
                return invalid;
            }
        }
        if (!std::isfinite(stack[n - 1]))
            return invalid;
    }
    return n == 1 ? stack[0] : invalid;
}
