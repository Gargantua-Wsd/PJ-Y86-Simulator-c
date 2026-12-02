#include "cpu_common.h"

//Y86-64六阶段顺序CPU，阶段之间只靠CPU结构体里的草稿字段传值

void fetch(CPU *cpu)
{
    uint64_t next = cpu->pc;    //游标从PC开始，读多少字节valP就是多少
    unsigned op = (unsigned)read_mem(cpu, next++, 1);
    if (cpu->stat != AOK) return;
    int i = cpu->icode = op >> 4;
    int f = cpu->ifun = op & 15;
    int max_fun = (i == I_JMP || i == I_RRMOVQ) ? 6 : (i == I_ALU ? 3 : 0);
    if (i > I_POPQ || f > max_fun) {
        cpu->stat = INS;
        return;
    }
    if (i == I_HALT) {
        cpu->stat = HLT;
        return;
    }
    cpu->rA = cpu->rB = RNONE;
    if ((i >= I_RRMOVQ && i <= I_ALU) || i == I_PUSHQ || i == I_POPQ) {
        unsigned regs = (unsigned)read_mem(cpu, next++, 1);
        if (cpu->stat != AOK) return;
        cpu->rA = regs >> 4;
        cpu->rB = regs & 15;
        if ((cpu->rA == RNONE) != (i == I_IRMOVQ) ||
            (cpu->rB == RNONE) != (i == I_PUSHQ || i == I_POPQ)) {
            cpu->stat = INS;
            return;
        }
    }
    if ((i >= I_IRMOVQ && i <= I_MRMOVQ) || i == I_JMP || i == I_CALL) {
        cpu->valC = read_mem(cpu, next, 8);
        if (cpu->stat != AOK) return;
        next += 8;
    }
    cpu->valP = next;
}

void decode(CPU *cpu)
{
    int srcA = RNONE, srcB = RNONE;

    //先按icode定srcA/srcB，栈指令的源是RSP
    switch (cpu->icode) {
    case I_HALT: case I_NOP:
    case I_IRMOVQ: case I_JMP:
        break;
    case I_RRMOVQ:
        srcA = cpu->rA;
        break;
    case I_RMMOVQ: case I_ALU:
        srcA = cpu->rA;
        srcB = cpu->rB;
        break;
    case I_MRMOVQ:
        srcB = cpu->rB;
        break;
    case I_PUSHQ:
        srcA = cpu->rA;
        srcB = RSP;
        break;
    case I_POPQ: case I_RET:
        srcA = RSP;
        srcB = RSP;
        break;
    case I_CALL:
        srcB = RSP;
        break;
    }

    cpu->valA = srcA == RNONE ? 0 : cpu->reg[srcA];
    cpu->valB = srcB == RNONE ? 0 : cpu->reg[srcB];
}

void execute(CPU *cpu)
{
    uint64_t a = cpu->valA, b = cpu->valB, result, overflow = 0;
    switch (cpu->icode) {
    case I_RRMOVQ:
        cpu->valE = a;
        cpu->cnd = check_cond(cpu, cpu->ifun);
        break;
    case I_JMP:
        cpu->cnd = check_cond(cpu, cpu->ifun);
        break;
    case I_IRMOVQ: cpu->valE = cpu->valC; break;
    case I_MRMOVQ: case I_RMMOVQ: cpu->valE = b + cpu->valC; break;
    case I_PUSHQ: case I_CALL: cpu->valE = b - 8; break;
    case I_POPQ: case I_RET: cpu->valE = b + 8; break;
    case I_ALU:
        //add/sub算OF，and/xor保持初始的0
        switch (cpu->ifun) {
        case 0:
            result = b + a;
            overflow = ~(b ^ a) & (b ^ result);
            break;
        case 1:
            result = b - a;
            overflow = (b ^ a) & (b ^ result);
            break;
        case 2: result = b & a; break;
        default: result = b ^ a; break;
        }
        cpu->valE = result;
        cpu->zf = result == 0;
        cpu->sf = (int)(result >> 63);
        cpu->of = (int)(overflow >> 63);
    }
}

void memory_stage(CPU *cpu)
{
    //只有6条指令访存，写用valE当地址，popq/ret从valA读
    switch (cpu->icode) {
    case I_RMMOVQ: case I_PUSHQ: write_mem(cpu, cpu->valE, 8, cpu->valA); break;
    case I_CALL: write_mem(cpu, cpu->valE, 8, cpu->valP); break;
    case I_MRMOVQ: cpu->valM = read_mem(cpu, cpu->valE, 8); break;
    case I_RET: case I_POPQ: cpu->valM = read_mem(cpu, cpu->valA, 8); break;
    }
}

void write_back(CPU *cpu)
{
    switch (cpu->icode) {
    case I_RRMOVQ:
        if (cpu->cnd) cpu->reg[cpu->rB] = cpu->valE;
        break;
    case I_ALU: case I_IRMOVQ: cpu->reg[cpu->rB] = cpu->valE; break;
    case I_PUSHQ: case I_POPQ: case I_CALL: case I_RET: cpu->reg[RSP] = cpu->valE; break;
    }
    //popq写两次RSP，valM要盖掉刚写进去的新栈顶
    if (cpu->icode == I_POPQ || cpu->icode == I_MRMOVQ)
        cpu->reg[cpu->rA] = cpu->valM;
}

void update_pc(CPU *cpu)
{
    //PC只在这里改：顺序走valP，call/跳转走valC，ret走valM
    if (cpu->icode == I_CALL || (cpu->icode == I_JMP && cpu->cnd))
        cpu->pc = cpu->valC;
    else if (cpu->icode == I_RET)
        cpu->pc = cpu->valM;
    else
        cpu->pc = cpu->valP;
}
