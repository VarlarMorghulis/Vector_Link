#pragma once
#include <QHash>
#include <QVector>
#include <QString>
#include <QStringList>

// Input names are resolved once. The hot path uses only indices and a fixed stack.
class MathExpression
{
public:
    bool compile(const QString &source, const QHash<QString, quint16> &variables, QString *error);

    const QVector<quint16> &inputs() const { return m_inputs; }

    QVector<int> route(const QVector<quint16> &ids) const;
    double evaluate(const QVector<float> &values, quint8 mask, const QVector<int> &indices) const;

private:
    enum Op { Literal, Input, Plus, Minus, Multiply, Divide, Power, Negate, Sqrt, Abs, Sin, Cos, Min, Max };

    struct Instruction {
        Op op;
        double value;
    };

    QVector<Instruction> m_code;
    QVector<quint16> m_inputs;
};

struct MathChannel {
    QString key, name, unit, expression, color;
    int axis = 0;
    bool right = false;
    bool enabled = true;
    MathExpression program;
};

struct WaveSelection {
    QVector<quint16> ids;
    QStringList active;
    void addSource(quint16 id);
    bool addFormula(const MathChannel &item, const QVector<quint16> &available, int limit);
};
