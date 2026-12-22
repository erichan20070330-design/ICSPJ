#include "cpu_common.h"

/* 每个阶段通过 CPU 结构体中的暂存值传递数据。请补全以下六个阶段。 */
void fetch(CPU *cpu)
{
    uint64_t byte0 = read_mem(cpu, cpu->pc, 1);
    if (cpu->stat != AOK) return;

    cpu->icode = (int)(byte0 >> 4);
    cpu->ifun = (int)(byte0 & 15);

    // 检查指令类别
    if (cpu->icode > I_POPQ) {
        cpu->stat = INS;
        return;
    }

    // 检查指令子功能
    int max_ifun = 0;

    if (cpu->icode == I_ALU)
        max_ifun = 3;
    else if (cpu->icode == I_RRMOVQ || cpu->icode == I_JMP)
        max_ifun = 6;

    if (cpu->ifun > max_ifun) {
        cpu->stat = INS;
        return;
    }

    // 判断指令包含哪些字段
    int need_reg = (cpu->icode >= I_RRMOVQ &&
                    cpu->icode <= I_ALU)
                    || cpu->icode == I_PUSHQ
                    || cpu->icode == I_POPQ;

    int need_valC = (cpu->icode >= I_IRMOVQ &&
                     cpu->icode <= I_MRMOVQ)
                     || cpu->icode == I_JMP
                     || cpu->icode == I_CALL;

    uint64_t pos = cpu->pc + 1;

    cpu->rA = RNONE;
    cpu->rB = RNONE;
    cpu->valC = 0;

    // 读取并检查寄存器字节
    if (need_reg) {
        uint64_t byte1 = read_mem(cpu, pos, 1);
        if (cpu->stat != AOK) return;

        cpu->rA = byte1 >> 4;
        cpu->rB = byte1 & 0xF;
        pos++;

        int valid_reg;

        if (cpu->icode == I_IRMOVQ)
            valid_reg = cpu->rA == RNONE && cpu->rB != RNONE;
        else if (cpu->icode == I_PUSHQ || cpu->icode == I_POPQ)
            valid_reg = cpu->rA != RNONE && cpu->rB == RNONE;
        else
            valid_reg = cpu->rA != RNONE && cpu->rB != RNONE;

        if (!valid_reg) {
            cpu->stat = INS;
            return;
        }
    }

    // 读取8字节常数
    if (need_valC) {
        cpu->valC = read_mem(cpu, pos, 8);
        if (cpu->stat != AOK) return;

        pos += 8;
    }

    // 计算下一条顺序指令的地址
    cpu->valP = pos;

    if (cpu->icode == I_HALT)
        cpu->stat = HLT;
}

void decode(CPU *cpu)
{
    int srcA = RNONE;
    int srcB = RNONE;

    // 选择 valA 的来源
    switch (cpu->icode) {
        case I_RRMOVQ:
        case I_RMMOVQ:
        case I_ALU:
        case I_PUSHQ:
            srcA = cpu->rA;
            break;

        case I_POPQ:
        case I_RET:
            srcA = RSP;
            break;
    }

    // 选择 valB 的来源
    switch (cpu->icode) {
        case I_ALU:
        case I_RMMOVQ:
        case I_MRMOVQ:
            srcB = cpu->rB;
            break;

        case I_PUSHQ:
        case I_POPQ:
        case I_CALL:
        case I_RET:
            srcB = RSP;
            break;
    }

    cpu->valA = (srcA == RNONE) ? 0 : cpu->reg[srcA];
    cpu->valB = (srcB == RNONE) ? 0 : cpu->reg[srcB];
}

void execute(CPU *cpu)
{
    uint64_t a = cpu->valA;
    uint64_t b = cpu->valB;
    uint64_t c = cpu->valC;

    cpu->valE = 0;
    cpu->cnd = 0;

    switch (cpu->icode) {

        // 寄存器传送与条件传送
        case I_RRMOVQ:
            cpu->valE = a;
            cpu->cnd = check_cond(cpu, cpu->ifun);
            break;

        // 立即数传送
        case I_IRMOVQ:
            cpu->valE = c;
            break;

        // 计算内存地址
        case I_RMMOVQ:
        case I_MRMOVQ:
            cpu->valE = b + c;
            break;

        // 压栈与函数调用
        case I_PUSHQ:
        case I_CALL:
            cpu->valE = b - 8;
            break;

        // 出栈与函数返回
        case I_POPQ:
        case I_RET:
            cpu->valE = b + 8;
            break;

        // 条件跳转
        case I_JMP:
            cpu->cnd = check_cond(cpu, cpu->ifun);
            break;

        // 算术逻辑运算
        case I_ALU:
        {
            uint64_t result = 0;

            switch (cpu->ifun) {
                case 0:
                    result = b + a;
                    break;

                case 1:
                    result = b - a;
                    break;

                case 2:
                    result = b & a;
                    break;

                case 3:
                    result = b ^ a;
                    break;
            }

            cpu->valE = result;

            // 获取符号位
            int sa = a >> 63;
            int sb = b >> 63;
            int sr = result >> 63;

            // 更新条件码
            cpu->zf = (result == 0);
            cpu->sf = sr;
            cpu->of = 0;

            if (cpu->ifun == 0)
                cpu->of = (sa == sb) && (sr != sb);

            else if (cpu->ifun == 1)
                cpu->of = (sa != sb) && (sr != sb);

            break;
        }
    }
}

void memory_stage(CPU *cpu)
{
    cpu->valM = 0;

    switch (cpu->icode) {

        // 寄存器写入内存
        case I_RMMOVQ:
        case I_PUSHQ:
            write_mem(cpu, cpu->valE, 8, cpu->valA);
            break;

        // 从内存读取数据
        case I_MRMOVQ:
            cpu->valM = read_mem(cpu, cpu->valE, 8);
            break;

        // 将返回地址压入栈
        case I_CALL:
            write_mem(cpu, cpu->valE, 8, cpu->valP);
            break;

        // 从旧栈顶读取数据
        case I_POPQ:
        case I_RET:
            cpu->valM = read_mem(cpu, cpu->valA, 8);
            break;
    }
}

void write_back(CPU *cpu)
{
    int dstE = RNONE;
    int dstM = RNONE;

    // 选择 valE 的目标寄存器
    switch (cpu->icode) {

        case I_RRMOVQ:
            if (cpu->cnd)
                dstE = cpu->rB;
            break;

        case I_IRMOVQ:
        case I_ALU:
            dstE = cpu->rB;
            break;

        case I_PUSHQ:
        case I_POPQ:
        case I_CALL:
        case I_RET:
            dstE = RSP;
            break;
    }

    // 选择 valM 的目标寄存器
    switch (cpu->icode) {

        case I_MRMOVQ:
        case I_POPQ:
            dstM = cpu->rA;
            break;
    }

    // 先写入 ALU 结果
    if (dstE != RNONE)
        cpu->reg[dstE] = cpu->valE;

    // 再写入内存读取结果
    if (dstM != RNONE)
        cpu->reg[dstM] = cpu->valM;
}

void update_pc(CPU *cpu)
{
    switch (cpu->icode) {

        case I_CALL:
            cpu->pc = cpu->valC;
            break;

        case I_JMP:
            cpu->pc = cpu->cnd ? cpu->valC : cpu->valP;
            break;

        case I_RET:
            cpu->pc = cpu->valM;
            break;

        default:
            cpu->pc = cpu->valP;
            break;
    }
}
