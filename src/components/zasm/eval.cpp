// This is only used for the debugger.

#include "components/zasm/eval.h"

#include <expected>
#include "components/zasm/debug_data.h"
#include "components/zasm/defines.h"
#include <cctype>
#include <optional>
#include <stdexcept>
#include <fmt/ranges.h>
#include <string>
#include <string_view>

ExpressionParser::ExpressionParser(std::string s) : input(s)
{
}

char ExpressionParser::peek()
{
	return pos < input.size() ? input[pos] : 0;
}

char ExpressionParser::get()
{
	return pos < input.size() ? input[pos++] : 0;
}

void ExpressionParser::skipWhitespace()
{
	while (isspace(peek()))
		pos++;
}

bool ExpressionParser::match(char c)
{
	skipWhitespace();
	if (peek() == c)
	{
		pos++;
		return true;
	}
	return false;
}

std::expected<std::shared_ptr<ExprNode>, std::string> ExpressionParser::parseExpression()
{
	try {
		auto node = parseAssignment();
		skipWhitespace();
		if (pos < input.size())
			throw std::runtime_error("Unexpected input: " + input.substr(pos));
		return node;
	} catch (const std::exception& e) {
		return std::unexpected(e.what());
	}
}

std::shared_ptr<ExprNode> ExpressionParser::parseAssignment()
{
	auto left = parseLogicalOr();
	skipWhitespace();

	// Check for '=' (but not '==').
	if (peek() == '=' && (pos + 1 >= input.size() || input[pos + 1] != '='))
	{
		get(); // Consume '='
		auto right = parseAssignment();
		left = std::make_shared<AssignmentNode>(left, right);
	}

	return left;
}

std::shared_ptr<ExprNode> ExpressionParser::parseLogicalOr()
{
	auto left = parseLogicalAnd();
	skipWhitespace();
	while (peek() == '|' && pos + 1 < input.size() && input[pos + 1] == '|')
	{
		pos += 2; // Consume ||
		auto right = parseLogicalAnd();
		left = std::make_shared<BinaryOpNode>("||", left, right);
	}
	return left;
}

std::shared_ptr<ExprNode> ExpressionParser::parseLogicalAnd()
{
	auto left = parseBitOr();
	skipWhitespace();
	while (peek() == '&' && pos + 1 < input.size() && input[pos + 1] == '&')
	{
		pos += 2; // Consume &&
		auto right = parseBitOr();
		left = std::make_shared<BinaryOpNode>("&&", left, right);
	}
	return left;
}

std::shared_ptr<ExprNode> ExpressionParser::parseBitOr()
{
	auto left = parseBitXor();
	skipWhitespace();
	while (peek() == '|')
	{
		// If next char is |, it's a Logical OR, let the parent handle it
		if (pos + 1 < input.size() && input[pos + 1] == '|')
			break;

		std::string op(1, get());
		auto right = parseBitXor();
		left = std::make_shared<BinaryOpNode>(op, left, right);
	}
	return left;
}

std::shared_ptr<ExprNode> ExpressionParser::parseBitXor()
{
	auto left = parseBitAnd();
	skipWhitespace();
	while (peek() == '^')
	{
		std::string op(1, get());
		auto right = parseBitAnd();
		left = std::make_shared<BinaryOpNode>(op, left, right);
	}
	return left;
}

std::shared_ptr<ExprNode> ExpressionParser::parseBitAnd()
{
	auto left = parseEquality();
	skipWhitespace();
	while (peek() == '&')
	{
		// If next char is &, it's a Logical AND, let the parent handle it
		if (pos + 1 < input.size() && input[pos + 1] == '&')
			break;

		std::string op(1, get());
		auto right = parseEquality();
		left = std::make_shared<BinaryOpNode>(op, left, right);
	}
	return left;
}

std::shared_ptr<ExprNode> ExpressionParser::parseEquality()
{
	auto left = parseRelational();
	skipWhitespace();
	while (peek() == '=' || peek() == '!')
	{
		// Check for '==' or '!='
		if (peek() == '=' && pos + 1 < input.size() && input[pos + 1] == '=')
		{
			pos += 2;
			auto right = parseRelational();
			left = std::make_shared<BinaryOpNode>("==", left, right);
		}
		else if (peek() == '!' && pos + 1 < input.size() && input[pos + 1] == '=')
		{
			pos += 2;
			auto right = parseRelational();
			left = std::make_shared<BinaryOpNode>("!=", left, right);
		}
		else
		{
			break;
		}
	}
	return left;
}

std::shared_ptr<ExprNode> ExpressionParser::parseRelational()
{
	auto left = parseAdd();
	skipWhitespace();
	while (peek() == '<' || peek() == '>')
	{
		char first = get(); // Consume < or >
		std::string op(1, first);

		// Check for = (<= or >=)
		if (peek() == '=')
		{
			get();
			op += '=';
		}

		auto right = parseAdd();
		left = std::make_shared<BinaryOpNode>(op, left, right);
	}
	return left;
}

std::shared_ptr<ExprNode> ExpressionParser::parseAdd()
{
	auto left = parseFactor();
	skipWhitespace();
	while (peek() == '+' || peek() == '-')
	{
		std::string op(1, get());
		auto right = parseFactor();
		left = std::make_shared<BinaryOpNode>(op, left, right);
	}
	return left;
}

std::shared_ptr<ExprNode> ExpressionParser::parseFactor()
{
	auto left = parseUnary();
	skipWhitespace();
	while (peek() == '*' || peek() == '/' || peek() == '%')
	{
		std::string op(1, get());
		auto right = parseUnary();
		left = std::make_shared<BinaryOpNode>(op, left, right);
	}
	return left;
}

std::shared_ptr<ExprNode> ExpressionParser::parseUnary()
{
	skipWhitespace();
	char c = peek();
	
	if (c == '~' || c == '-' || c == '!') 
	{
		std::string op(1, get()); // Consume operator
		auto right = parseUnary(); // Recursive (allows ~~x)
		return std::make_shared<UnaryOpNode>(op, right);
	}
	
	return parsePrimary();
}

std::shared_ptr<ExprNode> ExpressionParser::parsePrimary()
{
	skipWhitespace();
	std::shared_ptr<ExprNode> left;
	char c = peek();

	if (match('"'))
	{
		std::string s;
		while (peek() != '"' && peek() != 0)
		{
			char nextChar = get();
			
			// Handle Escape Sequences
			if (nextChar == '\\')
			{
				if (peek() == 0) throw std::runtime_error("Unexpected end of string");
				
				char escaped = get();
				switch (escaped)
				{
					case 'n': s += '\n'; break;
					case 'r': s += '\r'; break;
					case 't': s += '\t'; break;
					case '\\': s += '\\'; break;
					case '"': s += '"'; break;
					case '0': s += '\0'; break;
					default: 
						// Unknown escape, just keep the character
						s += escaped; 
						break;
				}
			}
			else
			{
				s += nextChar;
			}
		}

		if (!match('"'))
			throw std::runtime_error("Unterminated string literal");

		left = std::make_shared<StringLiteralNode>(s);
	}
	else if (isdigit(c))
	{
		size_t start = pos;
		while (isdigit(peek()))
			pos++;

		std::string wholeStr = input.substr(start, pos - start);
		if (wholeStr.size() > 10)
			throw std::runtime_error("Number literal too large");

		int64_t whole = std::stoll(wholeStr);

		DebugValue dv;
		if (peek() == '.')
		{
			pos++;
			size_t frac_start = pos;
			while (isdigit(peek()))
				pos++;

			std::string fracStr = input.substr(frac_start, pos - frac_start);
			if (fracStr.empty())
				throw std::runtime_error("Expected digits after decimal point");
			if (fracStr.size() > 4)
				throw std::runtime_error("Number literal has too many decimal places (max 4)");
			fracStr.resize(4, '0'); // "5" is 0.5000

			int64_t value = whole * FIXED_ONE + std::stoll(fracStr);
			if (value > INT32_MAX)
				throw std::runtime_error("Number literal too large");

			dv.raw_value = value;
			dv.type = &BasicTypes[TYPE_INT];
		}
		else if (peek() == 'L')
		{
			pos++;
			if (whole > INT32_MAX)
				throw std::runtime_error("Number literal too large");

			dv.raw_value = whole;
			dv.type = &BasicTypes[TYPE_LONG];
		}
		else
		{
			int64_t value = whole * FIXED_ONE;
			if (value > INT32_MAX)
				throw std::runtime_error("Number literal too large");

			dv.raw_value = value;
			dv.type = &BasicTypes[TYPE_INT];
		}
		left = std::make_shared<LiteralNode>(dv);
	}
	else if (match('('))
	{
		left = parseAssignment();
		if (!match(')'))
			throw std::runtime_error("Expected ')'");
	}
	else if (isalpha(c) || c == '_' || input.compare(pos, 2, "::") == 0)
	{
		size_t start = pos;
		while (isalnum(peek()) || peek() == '_' || peek() == ':' || peek() == '.')
			pos++;
		std::string id = input.substr(start, pos - start);

		if (id == "new")
		{
			skipWhitespace();
			size_t c_start = pos;
			while (isalnum(peek()) || peek() == '_' || peek() == ':')
				pos++;
			std::string className = input.substr(c_start, pos - c_start);

			if (!match('('))
				throw std::runtime_error("Expected '(' after class name in new expression");

			std::vector<std::shared_ptr<ExprNode>> args;
			if (!match(')'))
			{
				do
				{
					args.push_back(parseAssignment());
				} while (match(','));

				if (!match(')'))
					throw std::runtime_error("Expected ')' after arguments");
			}

			size_t last_component = className.find_last_of(":");
			if (last_component != std::string::npos)
			{
				className += "::" + className.substr(last_component + 1);
			}
			else
			{
				className += "::" + className;
			}

			left = std::make_shared<FuncCallNode>(className, args);
		}
		else if (id == "true")
		{
			DebugValue value{};
			value.raw_value = FIXED_ONE;
			value.type = &BasicTypes[TYPE_BOOL];
			left = std::make_shared<LiteralNode>(value);
		}
		else if (id == "false")
		{
			DebugValue value{};
			value.raw_value = 0;
			value.type = &BasicTypes[TYPE_BOOL];
			left = std::make_shared<LiteralNode>(value);
		}
		else
		{
			left = std::make_shared<VarNode>(id);
		}
	}
	else
	{
		throw std::runtime_error("Unexpected character");
	}

	// Postfix loop (handle -> and () and [])
	while (true)
	{
		skipWhitespace();

		// Function Call
		if (match('('))
		{
			// Determine function name
			std::string funcName;
			if (auto v = dynamic_cast<VarNode*>(left.get()))
				funcName = v->identifier;
			else if (auto m = dynamic_cast<MemberAccessNode*>(left.get()))
				funcName = m->member_name;
			else
				throw std::runtime_error("Expression is not callable");

			std::vector<std::shared_ptr<ExprNode>> args;
			if (!match(')'))
			{
				do
				{
					args.push_back(parseAssignment());
				} while (match(','));
				if (!match(')'))
					throw std::runtime_error("Expected ')'");
			}

			auto call = std::make_shared<FuncCallNode>(funcName, args);

			// If previous node was MemberAccess, set Context
			if (left->type == E_MEMBER)
			{
				auto memNode = static_cast<MemberAccessNode*>(left.get());
				call->object_context = memNode->object;
			}

			left = call;
		}
		// Member Access
		else if (peek() == '-' && input[pos + 1] == '>')
		{
			pos += 2;
			skipWhitespace();

			size_t start = pos;
			while (isalnum(peek()) || peek() == '_')
				pos++;
			if (pos == start)
				throw std::runtime_error("Expected member name");

			std::string member = input.substr(start, pos - start);
			left = std::make_shared<MemberAccessNode>(left, member);
		}
		// Array indexing
		else if (match('[')) 
		{
			auto indexExpr = parseAssignment();
			if (!match(']'))
				throw std::runtime_error("Expected ']' after array index");
			left = std::make_shared<IndexNode>(left, indexExpr);
		}
		else
		{
			break;
		}
	}

	return left;
}

std::string find_expression_at(const std::string& line, int index)
{
	auto is_identifier_char = [&](int i) {
		return i >= 0 && i < (int)line.size() && (isalnum((unsigned char)line[i]) || line[i] == '_');
	};
	auto ends_with = [&](int end, std::string_view str) {
		return end >= (int)str.size() && line.compare(end - str.size(), str.size(), str) == 0;
	};
	auto skip_whitespace_back = [&](int i) {
		while (i > 0 && isspace((unsigned char)line[i - 1]))
			i--;
		return i;
	};

	if (!is_identifier_char(index))
		return "";

	int end = index;
	while (is_identifier_char(end))
		end++;

	int next = end;
	while (next < (int)line.size() && isspace((unsigned char)line[next]))
		next++;
	if (next < (int)line.size() && line[next] == '(')
		return "";

	// Go backwards over each part of the expression. `start` is where the last one found begins.
	int start = end;
	while (true)
	{
		// Skip any array indices and function arguments (or a parenthesized expression).
		bool found_brackets = false;
		while (start > 0 && (line[start - 1] == ']' || line[start - 1] == ')'))
		{
			int depth = 0;
			int i = start;
			while (i > 0)
			{
				char c = line[--i];
				if (c == ']' || c == ')')
					depth++;
				else if (c == '[' || c == '(')
					depth--;
				if (depth == 0)
					break;
			}
			if (depth != 0)
				return "";

			start = i;
			found_brackets = true;
			int before = skip_whitespace_back(start);
			if (is_identifier_char(before - 1) || ends_with(before, "]") || ends_with(before, ")"))
				start = before;
		}

		// The identifier, and the scopes it is in.
		int identifier_end = start;
		while (is_identifier_char(start - 1))
			start--;
		if (start == identifier_end && !found_brackets)
			return "";
		while (start != identifier_end && (ends_with(start, "::") || ends_with(start, ".")))
		{
			start -= line[start - 1] == ':' ? 2 : 1;
			while (is_identifier_char(start - 1))
				start--;
		}

		int before = skip_whitespace_back(start);
		// Not `x-->y`, which compares.
		if (!ends_with(before, "->") || ends_with(before, "-->"))
			break;

		start = skip_whitespace_back(before - 2);
	}

	return line.substr(start, end - start);
}

bool has_side_effects(const ExprNode* node)
{
	switch (node->type)
	{
		case E_LITERAL:
		case E_VAR:
			return false;

		case E_MEMBER:
			return has_side_effects(static_cast<const MemberAccessNode*>(node)->object.get());

		case E_UNARY:
			return has_side_effects(static_cast<const UnaryOpNode*>(node)->operand.get());

		case E_BINARY:
		{
			auto binary = static_cast<const BinaryOpNode*>(node);
			return has_side_effects(binary->left.get()) || has_side_effects(binary->right.get());
		}

		case E_INDEX:
		{
			auto index = static_cast<const IndexNode*>(node);
			return has_side_effects(index->base.get()) || has_side_effects(index->index.get());
		}

		// A string literal creates an array.
		case E_STRING:
		case E_CALL:
		case E_ASSIGN:
			return true;
	}

	return true;
}

ExpressionEvaluator::ExpressionEvaluator(const DebugData& dd, const DebugScope* scope, VMInterface& v)
	: debugData(dd), currentScope(scope), vm(v)
{
}

DebugValue ExpressionEvaluator::evaluate(std::shared_ptr<ExprNode> node)
{
	if (!node)
		return {0, &BasicTypes[TYPE_VOID], false};

	switch (node->type)
	{
		case E_LITERAL:
		{
			return static_cast<LiteralNode*>(node.get())->value;
		}

		case E_VAR:
		{
			auto varNode = static_cast<VarNode*>(node.get());
			const DebugSymbol* sym = debugData.resolveSymbol(varNode->identifier, currentScope);
			if (!sym)
				throw std::runtime_error("Unknown variable: " + varNode->identifier);
			return readSymbol(sym);
		}

		case E_MEMBER:
		{
			auto mem = static_cast<MemberAccessNode*>(node.get());
			DebugValue objVal = evaluate(mem->object);

			const DebugScope* cls = getClassScope(objVal.type);
			if (!cls)
				throw std::runtime_error("Accessing member of non-class type");

			const DebugSymbol* sym = debugData.resolveSymbol(mem->member_name, cls);
			if (!sym)
				throw std::runtime_error("Member not found: " + mem->member_name);

			auto result = vm.readObjectMember(objVal, sym);
			if (!result)
				throw std::runtime_error("Failed to read member: " + mem->member_name);

			return result.value();
		}

		case E_BINARY:
		{
			auto bin = static_cast<BinaryOpNode*>(node.get());

			// Handle logical ops with short-circuiting.
			if (bin->op == "&&" || bin->op == "||")
			{
				DebugValue l = evaluate(bin->left);
				bool l_true = (l.raw_value != 0);

				// Helper to determine '1' based on Fixed Point rules
				auto getTrueVal = [&](bool isFixed) { return FIXED_ONE; };

				if (bin->op == "&&")
				{
					if (!l_true)
						return {0, &BasicTypes[TYPE_BOOL], false}; // Short-circuit false.

					DebugValue r = evaluate(bin->right);
					return { (r.raw_value != 0) ? FIXED_ONE : 0, &BasicTypes[TYPE_BOOL], false };
				}
				else
				{
					if (l_true)
						return { getTrueVal(l.type->isFixed(debugData)), &BasicTypes[TYPE_BOOL], false }; // Short-circuit true.

					DebugValue r = evaluate(bin->right);
					return { (r.raw_value != 0) ? FIXED_ONE : 0, &BasicTypes[TYPE_BOOL], false };
				}
			}

			if (bin->op == "==" || bin->op == "!=" ||
				bin->op == "<" || bin->op == "<=" ||
				bin->op == ">" || bin->op == ">=")
			{
				DebugValue l = evaluate(bin->left);
				DebugValue r = evaluate(bin->right);

				int64_t l_val = l.raw_value;
				int64_t r_val = r.raw_value;

				bool res = false;
				if (bin->op == "==") res = (l_val == r_val);
				else if (bin->op == "!=") res = (l_val != r_val);
				else if (bin->op == "<")  res = (l_val < r_val);
				else if (bin->op == "<=") res = (l_val <= r_val);
				else if (bin->op == ">")  res = (l_val > r_val);
				else if (bin->op == ">=") res = (l_val >= r_val);

				return { res ? FIXED_ONE : 0, &BasicTypes[TYPE_BOOL], false };
			}

			DebugValue l = evaluate(bin->left);
			DebugValue r = evaluate(bin->right);
			return evalBinaryOp(bin->op, l, r);
		}

		case E_UNARY:
		{
			auto u = static_cast<UnaryOpNode*>(node.get());
			DebugValue val = evaluate(u->operand);

			if (u->op == "-")
			{
				val.raw_value = -val.raw_value;
			}
			else if (u->op == "~")
			{
				// The engine's bitwise-not works on the integer part for fixed values
				// (do_bitwisenot); longs operate on the raw value (do_bitwisenot32).
				if (!val.type->isLongValued(debugData))
					val.raw_value = ~(val.raw_value / FIXED_ONE) * FIXED_ONE;
				else
					val.raw_value = ~val.raw_value;
			}
			else if (u->op == "!")
			{
				val.raw_value = (val.raw_value == 0) ? FIXED_ONE : 0;
				val.type = &BasicTypes[TYPE_BOOL];
			}
			return val;
		}

		case E_CALL:
		{
			auto call = static_cast<FuncCallNode*>(node.get());

			// Evaluate args.
			std::vector<DebugValue> argValues;
			std::vector<const DebugType*> argTypes;
			for (auto& arg : call->args)
			{
				DebugValue v = evaluate(arg);
				argValues.push_back(v);
				argTypes.push_back(v.type);
			}

			const DebugScope* searchScope = currentScope;
			int thisRawValue = 0;
			if (call->object_context)
			{
				DebugValue objVal = evaluate(call->object_context);
				searchScope = getClassScope(objVal.type);
				thisRawValue = objVal.raw_value;
			}

			const DebugScope* funcScope = resolveOverload(call->name, argTypes, searchScope);
			if (!funcScope)
				throw std::runtime_error("No matching function: " + call->name);

			auto symbols = debugData.getChildSymbols(funcScope);
			size_t numFixedParams = 0;
			bool hasVarargs = false;
			const DebugSymbol* varArgsSymbol = nullptr;

			for (auto& symbol : symbols)
			{
				if (symbol->flags & SYM_FLAG_HIDDEN)
					continue;

				if (symbol->flags & SYM_FLAG_VARARGS)
				{
					hasVarargs = true;
					varArgsSymbol = symbol;
					continue;
				}

				numFixedParams++;
			}

			// A function that has a 'this' declares it as a hidden symbol.
			const DebugSymbol* thisSymbol = !symbols.empty() && (symbols.front()->flags & SYM_FLAG_HIDDEN) ? symbols.front() : nullptr;

			// A method called without an object uses the current 'this'. Constructors make their own.
			const DebugScope* parentScope = funcScope->parent_index != -1 ? &debugData.scopes[funcScope->parent_index] : nullptr;
			if (!call->object_context && parentScope && parentScope->tag == TAG_CLASS)
			{
				if (funcScope->name == parentScope->name)
				{
					thisSymbol = nullptr;
				}
				else if (thisSymbol)
				{
					if (!isWithinInstanceOf(parentScope))
						throw std::runtime_error("Cannot call without an object: " + call->name);

					thisRawValue = vm.getThisPointer();
					read_this_object = true;
				}
			}

			// Likewise, a non-static script function uses the instance variables of the current script.
			if (parentScope && parentScope->tag == TAG_SCRIPT && !(funcScope->flags & SCOPE_FLAG_STATIC_FN))
			{
				if (!isWithinInstanceOf(parentScope))
					throw std::runtime_error("Cannot call from outside its script: " + call->name);

				read_script_variable = true;
			}

			// Determine how to set 'this' context (if any).
			int thisZasmVar = 0;
			bool passThisUsingStack = false;
			if (thisSymbol)
			{
				if (thisSymbol->storage == LOC_REGISTER)
					thisZasmVar = thisSymbol->offset;
				else
					passThisUsingStack = true;
			}

			std::vector<int32_t> rawArgs;
			if (passThisUsingStack)
				rawArgs.push_back(thisRawValue);
			for (int i = 0; i < numFixedParams; i++)
				rawArgs.push_back(argValues[i].raw_value);

			if (hasVarargs)
			{
				std::vector<int32_t> rawVarArgs;
				for (size_t i = numFixedParams; i < argValues.size(); ++i)
					rawVarArgs.push_back(argValues[i].raw_value);

				auto arrayType = debugData.getType(varArgsSymbol->type_id);
				auto array = vm.createArray(rawVarArgs, arrayType);
				rawArgs.push_back(array.raw_value);
			}

			auto result = vm.executeSandboxed(funcScope->start_pc, thisZasmVar, thisRawValue, rawArgs);
			if (!result)
				throw std::runtime_error(result.error());

			DebugValue res{};
			res.type = debugData.getType(funcScope->type_id);
			res.raw_value = res.type->isVoid(debugData) ? 0 : result.value();
			return res;
		}

		case E_INDEX:
		{
			auto idxNode = static_cast<IndexNode*>(node.get());

			DebugValue arrVal = evaluate(idxNode->base);
			arrVal.type = arrVal.type->asNonConst(debugData);

			if (arrVal.type->tag != TYPE_ARRAY)
				throw std::runtime_error("Indexing applied to non-array type");

			DebugValue indexVal = evaluate(idxNode->index);

			// It doesn't matter what type the value is - ZScript always divides the index by 10000.
			int32_t index = indexVal.raw_value / FIXED_ONE;
			auto v = vm.readArrayElement(arrVal, index);
			if (!v)
				throw std::runtime_error("Invalid index for array");

			auto res = *v;
			res.is_lvalue = true;
			return res;
		}

		case E_STRING:
		{
			auto sNode = static_cast<StringLiteralNode*>(node.get());
			return vm.createString(sNode->value);
		}

		case E_ASSIGN:
		{
			auto assign = static_cast<AssignmentNode*>(node.get());
			DebugValue val = evaluate(assign->value);
			assignTo(assign->target, val);
			return val;
		}
	}

	return {0, 0, false};
}

DebugValue ExpressionEvaluator::readSymbol(const DebugSymbol* sym)
{
	if (sym->storage == LOC_STACK)
		read_stack_variable = true;
	else if (sym->storage == LOC_SCRIPT_INSTANCE)
		read_script_variable = true;
	else if (sym->storage == LOC_CLASS || (sym->storage == LOC_REGISTER && sym->offset == CLASS_THISKEY))
		read_this_object = true;

	if (sym->storage == LOC_CLASS)
	{
		int32_t thisPtr = vm.getThisPointer();
		if (auto v = vm.readObjectMember(DebugValue{thisPtr, nullptr}, sym))
			return v.value();
	}
	
	DebugValue v{};
	v.type = debugData.getType(sym->type_id);
	v.is_lvalue = true;

	if (sym->storage == CONSTANT)
		v.raw_value = sym->offset;
	else if (sym->storage == LOC_GLOBAL)
		v.raw_value = vm.readGlobal(sym->offset);
	else if (sym->storage == LOC_SCRIPT_INSTANCE)
		v.raw_value = vm.readScript(sym->offset);
	else if (sym->storage == LOC_STACK)
		v.raw_value = vm.readStack(sym->offset);
	else if (sym->storage == LOC_REGISTER)
		v.raw_value = vm.readRegister(sym->offset);

	return v;
}

void ExpressionEvaluator::assignTo(std::shared_ptr<ExprNode> target, DebugValue val)
{
	if (target->type == E_VAR)
	{
		auto varNode = static_cast<VarNode*>(target.get());
		const DebugSymbol* sym = debugData.resolveSymbol(varNode->identifier, currentScope);

		if (!sym) throw std::runtime_error("Cannot assign to unknown variable: " + varNode->identifier);

		if (sym->storage == CONSTANT)
			throw std::runtime_error("Cannot assign to constant: " + varNode->identifier);
		if (debugData.getType(sym->type_id)->tag == TYPE_CONST)
			throw std::runtime_error("Cannot assign to const variable: " + varNode->identifier);

		if (!vm.writeVariable(sym, val))
			throw std::runtime_error("Failed to write to variable: " + varNode->identifier);
	}
	else if (target->type == E_MEMBER)
	{
		auto memNode = static_cast<MemberAccessNode*>(target.get());

		DebugValue objVal = evaluate(memNode->object);

		const DebugScope* cls = getClassScope(objVal.type);
		if (!cls) throw std::runtime_error("Assignment to member of non-class type");

		const DebugSymbol* sym = debugData.resolveSymbol(memNode->member_name, cls);
		if (!sym) throw std::runtime_error("Member not found: " + memNode->member_name);

		if (!vm.writeObjectMember(objVal, sym, val))
			throw std::runtime_error("Failed to write to member: " + memNode->member_name);
	}
	else if (target->type == E_INDEX)
	{
		auto idxNode = static_cast<IndexNode*>(target.get());
		DebugValue arrVal = evaluate(idxNode->base);

		const DebugType* baseType = arrVal.type->asNonConst(debugData);
		if (baseType->tag != TYPE_ARRAY)
			throw std::runtime_error("Assignment to index of non-array type");

		DebugValue indexVal = evaluate(idxNode->index);
		if (!vm.writeArrayElement(arrVal, indexVal.raw_value / FIXED_ONE, val))
			throw std::runtime_error("Array assignment failed (Index out of bounds?)");
	}
	else
	{
		throw std::runtime_error("Expression is not an l-value (cannot be assigned to)");
	}
}

DebugValue ExpressionEvaluator::evalBinaryOp(const std::string& op, DebugValue l, DebugValue r)
{
	int32_t l_val = l.raw_value;
	int32_t r_val = r.raw_value;
	const DebugType* lType = l.type->asNonConst(debugData);
	const DebugType* rType = r.type->asNonConst(debugData);

	if (lType->isString(debugData) || rType->isString(debugData))
		throw std::runtime_error("Binary operations on strings not supported.");

	// Same as the compiler: the result is a long if either operand is, else an int.
	bool is_long = l.type->isLongValued(debugData) || r.type->isLongValued(debugData);

	if (lType->tag == TYPE_BITFLAGS)
	{
		if (rType->tag != TYPE_BITFLAGS || lType->extra != rType->extra)
			throw std::runtime_error("Bitflags operation requires matching types.");

		if (op == "|" || op == "&" || op == "^")
		{
			DebugValue res = l;

			bool fixed = !lType->isLongValued(debugData);
			int l_val = fixed ? l.raw_value / FIXED_ONE : l.raw_value;
			int r_val = fixed ? r.raw_value / FIXED_ONE : r.raw_value;

			if (op == "|") res.raw_value = l_val | r_val;
			if (op == "&") res.raw_value = l_val & r_val;
			if (op == "^") res.raw_value = l_val ^ r_val;

			if (fixed) res.raw_value *= FIXED_ONE;

			return res;
		}
		throw std::runtime_error("Invalid operation '" + op + "' for Bitflags.");
	}

	DebugValue res{};
	res.type = is_long ? &BasicTypes[TYPE_LONG] : &BasicTypes[TYPE_INT];

	if (op == "|" || op == "&" || op == "^")
	{
		// The engine's bitwise ops work on the integer part of fixed values (do_and etc.), and on
		// the raw values if either is a long (do_and32 etc.).
		int32_t l_bits = is_long ? l_val : l_val / FIXED_ONE;
		int32_t r_bits = is_long ? r_val : r_val / FIXED_ONE;

		int32_t bits;
		if (op == "|") bits = l_bits | r_bits;
		else if (op == "&") bits = l_bits & r_bits;
		else bits = l_bits ^ r_bits;

		res.raw_value = is_long ? bits : bits * FIXED_ONE;
		return res;
	}

	// The engine adds and subtracts raw values, but always multiplies and divides as fixed-point -
	// even longs (do_mult, do_div), so 2L * 3L is 0L.
	if (op == "+")
		res.raw_value = l_val + r_val;
	else if (op == "-")
		res.raw_value = l_val - r_val;
	else if (op == "*")
		res.raw_value = (int32_t)(((int64_t)l_val * r_val) / FIXED_ONE);
	else if (op == "/")
	{
		if (r_val == 0)
			throw std::runtime_error("Divide by zero");
		// The 64-bit divide can't overflow, even for INT_MIN / -1. The truncation wraps.
		res.raw_value = (int32_t)(((int64_t)l_val * FIXED_ONE) / r_val);
	}
	else if (op == "%")
	{
		// The engine's modulo works on the raw value for both fixed and long values
		// (do_mod), so 7.5 % 2 is 1.5. INT_MIN % -1 overflows, but x % -1 is always 0.
		if (r_val == 0)
			throw std::runtime_error("Modulo by zero");
		res.raw_value = (r_val == -1) ? 0 : l_val % r_val;
	}
	return res;
}

const DebugScope* ExpressionEvaluator::getClassScope(const DebugType* type)
{
	type = type->asNonConst(debugData);
	if (type->tag == TYPE_CLASS)
		return &debugData.scopes[type->extra];
	return nullptr;
}

// Whether the current scope is in a non-static function of the given class or script.
bool ExpressionEvaluator::isWithinInstanceOf(const DebugScope* scope)
{
	for (const DebugScope* cur = currentScope; cur; cur = cur->parent_index != -1 ? &debugData.scopes[cur->parent_index] : nullptr)
	{
		if (cur == scope)
			return true;
		if (cur->tag == TAG_FUNCTION && (cur->flags & SCOPE_FLAG_STATIC_FN))
			return false;
	}

	return false;
}

const DebugScope* ExpressionEvaluator::resolveOverload(const std::string& name, const std::vector<const DebugType*>& argTypes, const DebugScope* scope)
{
	auto candidates = debugData.resolveFunctions(name, scope);

	const DebugScope* bestMatch = nullptr;
	int bestScore = -1;
	bool isAmbiguous = false;
	bool bestIsVararg = false;

	for (const auto* func : candidates)
	{
		std::vector<const DebugType*> paramTypes;
		auto paramSymbols = debugData.getChildSymbols(func);
		bool isVararg = false;

		for (size_t i = 0; i < paramSymbols.size(); ++i)
		{
			auto param = paramSymbols[i];

			// If a function has a 'this' context, it is represented as as hidden variable in the
			// function scope. Ignore them for purposes of matching what function to call.
			if (param->flags & DebugSymbolFlags::SYM_FLAG_HIDDEN)
				continue;

			paramTypes.push_back(debugData.getType(param->type_id));

			// Check if this specific symbol is marked as varargs
			// (Usually this is the last parameter)
			if (param->flags & DebugSymbolFlags::SYM_FLAG_VARARGS)
				isVararg = true;
		}

		size_t numFixed = isVararg ? paramTypes.size() - 1 : paramTypes.size();

		// Must have at least enough args to cover the fixed parameters.
		if (argTypes.size() < numFixed)
			continue;

		// If not vararg, count must be exact.
		if (!isVararg && argTypes.size() != numFixed)
			continue;

		int score = 0;
		bool compatible = true;

		for (size_t i = 0; i < argTypes.size(); i++)
		{
			const DebugType* targetType;

			// Determine if we are matching a fixed param or the vararg tail.
			if (i < numFixed) {
				targetType = paramTypes[i];
			} else {
				// All remaining args match against the vararg element type.
				targetType = paramTypes.back()->asNonConst(debugData);

				// Should always be an array, but check to be sure.
				if (!targetType->isArray(debugData))
				{
					compatible = false;
					break;
				}

				targetType = debugData.getType(targetType->extra);
			}

			// Whether either is const makes no difference.
			if (argTypes[i]->asNonConst(debugData) == targetType->asNonConst(debugData)) {
				score += 10;
			} else if (targetType->isUntyped(debugData)) {
				score += 5;
			} else if (debugData.canCoerceTypes(argTypes[i], targetType)) {
				score += 1;
			} else {
				compatible = false;
				break;
			}
		}

		if (compatible)
		{
			if (score > bestScore)
			{
				bestScore = score;
				bestMatch = func;
				bestIsVararg = isVararg;
				isAmbiguous = false;
			}
			else if (score == bestScore)
			{
				// Tie-Breaker: Prefer non-vararg functions over vararg functions
				// e.g. func(int) vs func(int, ...) called with func(1).
				if (bestIsVararg && !isVararg)
				{
					bestMatch = func;
					bestIsVararg = false;
					isAmbiguous = false;
				}
				else if (bestIsVararg == isVararg)
				{
					isAmbiguous = true;
				}
			}
		}
	}

	if (isAmbiguous)
		throw std::runtime_error("Ambiguous function call '" + name + "'. Multiple overloads match.");

	return bestMatch;
}
