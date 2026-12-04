#include "base/util.h"
#include "parser/BuildVisitors.h"
#include "parser/ByteCode.h"
#include "parser/CompileOption.h"
#include "parser/CompilerUtils.h"
#include "parser/ParserHelper.h"
#include "parserDefs.h"
#include "Scope.h"

#include <set>
#include "CompileError.h"
#include "LibrarySymbols.h"
#include "Types.h"
#include "ZScript.h"
#include "components/zasm/table.h"
#include "components/zasm/serialize.h"

using namespace ZScript;
using namespace util;
using std::set;
using std::shared_ptr;


static inline void trimBadFunctions(std::vector<Function*>& functions,
	std::vector<DataType const*> const& parameterTypes,
	Scope const* caller_scope, bool trimClasses, bool trimScripts,
	bool* static_trim = nullptr);

////////////////////////////////////////////////////////////////
// Scope

Scope::Scope(TypeStore& typeStore)
	: lexical_options_scope(nullptr), typeStore_(typeStore), name_(std::nullopt), in_static_init(false)
{
	id = ScopeID++;
}

Scope::Scope(TypeStore& typeStore, string const& name)
	: lexical_options_scope(nullptr), typeStore_(typeStore), name_(name), in_static_init(false)
{
	id = ScopeID++;
}

void Scope::invalidateStackSize()
{
	if (Scope* parent = getParent())
		parent->invalidateStackSize();
}

void Scope::initFunctionBinding(Function* fn, CompileErrorHandler* handler)
{
	auto& parsed_comment = fn->getNode()->getParsedComment();
	if (auto depr_message = parsed_comment.get_tag("deprecated"))
	{
		fn->setFlag(FUNCFLAG_DEPRECATED);
		fn->setInfo(*depr_message);
	}
	
	if (!fn->isBinding())
		return;
	
	if (parsed_comment.contains_tag("delete"))
	{
		fn->setFlag(FUNCFLAG_NIL);
		return;
	}

	// All internal binding functions are inline.
	fn->setFlag(FUNCFLAG_INLINE);

	for (auto alias : parsed_comment.get_multi_tag("alias"))
	{
		auto alias_fn = fn->createAlias(alias);
		addAlias(alias_fn, handler);
	}

	for (auto alias : parsed_comment.get_multi_tag("deprecated_alias"))
	{
		auto alias_fn = fn->createAlias(alias);
		alias_fn->setFlag(FUNCFLAG_DEPRECATED);
		alias_fn->setInfo(fmt::format("Use {} instead", fn->name));
		addAlias(alias_fn, handler);
	}

	if (parsed_comment.contains_tag("exit"))
		fn->setFlag(FUNCFLAG_EXITS|FUNCFLAG_NEVER_RETURN);
	
	if (parsed_comment.contains_tag("reassign_ptr"))
		fn->setIntFlag(IFUNCFLAG_REASSIGNPTR);

	std::vector<std::string> zasm_lines;
	if (auto zasm = parsed_comment.get_tag("zasm"))
		util::split(*zasm, zasm_lines, '\n');

	int stack_change = fn->numParams();
	if (fn->getClass() && !fn->getClass()->internalRefVarString.empty() && !fn->getFlag(FUNCFLAG_CONSTRUCTOR) && !fn->getFlag(FUNCFLAG_DESTRUCTOR))
		stack_change += 1;
	if (fn->getFlag(FUNCFLAG_VARARGS))
		stack_change -= 1;

	std::vector<std::shared_ptr<Opcode>> code;
	for (auto& op_string : zasm_lines)
	{
		// Everything after `;` is a comment.
		if (auto comment_start = op_string.find(';'); comment_start != std::string::npos)
			op_string.erase(comment_start);
		util::trimstr(op_string);

		if (op_string.empty())
			continue;

		// Note: this does not support vec or str args.
		std::vector<std::string> tokens;
		util::split(op_string, tokens, ' ');

		std::string command = tokens[0];
		auto sc = get_script_command(command);
		if (!sc)
		{
			handler->handleError(CompileError::BadInternal(fn->node, fmt::format("Invalid zasm command `{}`", command)));
			return;
		}

		if (sc->args != tokens.size() - 1)
		{
			handler->handleError(CompileError::BadInternal(fn->node, fmt::format("Wrong number of zasm args for command `{}`", command)));
			return;
		}

		for (int i = 1; i < tokens.size(); i++)
		{
			switch (sc->arg_type[i - 1])
			{
				case ARGTY::READ_REG:
				case ARGTY::WRITE_REG:
				case ARGTY::READWRITE_REG:
				{
					if (!get_script_variable(tokens[i]))
					{
						handler->handleError(CompileError::BadInternal(fn->node, fmt::format("Invalid zasm arg `{}` in command `{}`", tokens[i], command)));
						return;
					}
					break;
				}

				case ARGTY::LITERAL:
				{
					try {
						util::ffparse2(tokens[i], true);
					} catch (std::exception ex) {
						handler->handleError(CompileError::BadInternal(fn->node, fmt::format("Invalid zasm arg `{}` in command `{}` ({})", tokens[i], command, ex.what())));
						return;
					}
					break;
				}

				case ARGTY::COMPARE_OP:
				{
					if (!parse_zasm_compare_arg(tokens[i].c_str()))
					{
						handler->handleError(CompileError::BadInternal(fn->node, fmt::format("Invalid zasm arg `{}` in command `{}`", tokens[i], command)));
						return;
					}
					break;
				}

				case ARGTY::UNUSED_REG:
				default:
				{
					handler->handleError(CompileError::BadInternal(fn->node, fmt::format("Unsupported zasm arg type in command `{}`", command)));
					return;
				}
			}
		}

		if (sc->command == POP)
			stack_change -= 1;
		else if (sc->command == PUSHR || sc->command == PUSHV)
			stack_change += 1;
		else if (sc->command == POPARGS)
		{
			int num = util::ffparse2(tokens[2]);
			if (num >= 100)
			{
				handler->handleError(CompileError::BadInternal(fn->node, fmt::format("Popping way too much, make sure to use '0.0001' syntax")));
				return;
			}
			stack_change -= util::ffparse2(tokens[2]);
		}
		else if (sc->command == PUSHARGSR || sc->command == PUSHARGSV)
		{
			int num = util::ffparse2(tokens[2]);
			if (num >= 100)
			{
				handler->handleError(CompileError::BadInternal(fn->node, fmt::format("Pushing way too much, make sure to use '0.0001' syntax")));
				return;
			}
			stack_change += util::ffparse2(tokens[2]);
		}

		// Optimizations in the compiler will look at the class of the code in functions,
		// so do minimal parsing to cover that. For the rest, just do RawOpcode.
		if (sc->command == POP)
			addOpcode2(code, new OPopRegister(new VarArgument(StringToVar(tokens[1]))));
		// For the following commands, the final argument (the written value's
		// script_object_type) is filled in at each call site (see caseExprCall),
		// since only there is the value's type known.
		else if (sc->command == ARRAYPUSH)
			addOpcode2(code, new OArrayPush(new LiteralArgument(0)));
		else if (sc->command == STACKPUSHBACK)
			addOpcode2(code, new OStackPushBack(new VarArgument(StringToVar(tokens[1])), new LiteralArgument(0)));
		else if (sc->command == STACKPUSHFRONT)
			addOpcode2(code, new OStackPushFront(new VarArgument(StringToVar(tokens[1])), new LiteralArgument(0)));
		else if (sc->command == STACKSET)
			addOpcode2(code, new OStackSet(new VarArgument(StringToVar(tokens[1])), new VarArgument(StringToVar(tokens[2])), new LiteralArgument(0)));
		else if (sc->command == PUSHR)
			addOpcode2(code, new OPushRegister(new VarArgument(StringToVar(tokens[1]))));
		else if (sc->command == PUSHV)
			addOpcode2(code, new OPushImmediate(new LiteralArgument(util::ffparse2(tokens[1]))));
		else if (sc->command == TRACER)
			addOpcode2(code, new OTraceRegister(new VarArgument(StringToVar(tokens[1]))));
		else if (sc->command == SETR)
		{
			auto arg1 = new VarArgument(StringToVar(tokens[1]));
			auto arg2 = new VarArgument(StringToVar(tokens[2]));
			addOpcode2(code, new OSetRegister(arg1, arg2));
		}
		else if (sc->command == SETV)
		{
			auto arg1 = new VarArgument(StringToVar(tokens[1]));
			auto arg2 = new LiteralArgument(util::ffparse2(tokens[2]));
			addOpcode2(code, new OSetImmediate(arg1, arg2));
		}
		else
			addOpcode2(code, new RawOpcode(op_string));
	}

	if (code.empty())
	{
		handler->handleError(CompileError::BadInternal(fn->node, fmt::format("No @zasm provided for internal function `{}`", fn->name)));
		return;
	}

	if (stack_change != 0)
	{
		handler->handleError(CompileError::BadInternal(fn->node, fmt::format("Stack is not preserved - did you forget to POP the parameters?", fn->name)));
		return;
	}

	fn->giveCode(code);

	bool is_constexpr = fn->getFlag(FUNCFLAG_CONSTEXPR);
	bool found_constexpr_impl = setConstExprForBinding(fn);
	if (is_constexpr != found_constexpr_impl)
	{
		if (is_constexpr)
			handler->handleError(CompileError::BadInternal(fn->node, fmt::format("Function `{}` marked constexpr but no internal implementation was found", fn->name)));
		else
			handler->handleError(CompileError::BadInternal(fn->node, fmt::format("Function `{}` not marked constexpr but an internal constexpr implementation was found", fn->name)));
	}
}

// Inheritance

Scope* ZScript::getDescendant(Scope const& scope, vector<string> const& names, vector<string> const& delimiters)
{
	Scope* child = const_cast<Scope*>(&scope);
	vector<string>::const_iterator del = delimiters.begin();
	for (vector<string>::const_iterator it = names.begin();
	     child && it != names.end(); ++it)
	{
		child = child->getChild(*it);
		string str = *del;
		//Only allow `.` for scripts, and `::` for namespaces, when delimiting scope. -V
		if(!child || (child->isScript() && str.compare(".")) || (child->isNamespace() && str.compare("::")))
			return NULL;
		++del;
	}
	return child;
}

Scope* ZScript::lookupScope(Scope const& scope, string const& name, bool noUsing, AST& host, CompileErrorHandler* errorHandler)
{
	Scope* current = const_cast<Scope*>(&scope);
	Scope* first = current;
	Scope* found = NULL;
	while (current && !found)
	{
		if (Scope* child = current->getChild(name))
		{
			if(current->isFile() || current->isRoot()) //Only continue if the scope was file/root
				found = child;
			else return child;
		}

		current = current->getParent();
	}
	if(!noUsing)//handle Using Namespaces
	{
		vector<NamespaceScope*> namespaces = lookupUsingNamespaces(*first);
		for(vector<NamespaceScope*>::iterator it = namespaces.begin();
			it != namespaces.end(); ++it)
		{
			Scope* usingscope = *it;
			if (Scope* child = usingscope->getChild(name))
			{
				if(found && found != child)
					errorHandler->handleError(CompileError::TooManyVar(&host, name));

				found = child;
			}
		}
	}
	return found;
}

Scope* ZScript::lookupScope(Scope const& scope, vector<string> const& names, vector<string> const& delimiters, bool noUsing, AST& host, CompileErrorHandler* errorHandler)
{
	// Travel as far up the tree as needed for the first scope.
	Scope* current = lookupScope(scope, names.front(), noUsing, host, errorHandler);
	if (!current) return NULL;
	//string str = ;
	if((current->isScript() && delimiters.front().compare(".")) || (current->isNamespace() && delimiters.front().compare("::")))
			return NULL;
	// Descend with the rest of the names from the first found scope.
	vector<string> restOfNames(++names.begin(), names.end());
	vector<string> restOfDelimiters(++delimiters.begin(), delimiters.end());
	return getDescendant(*current, restOfNames, restOfDelimiters);
}

vector<Scope*> ZScript::lookupScopes(Scope const& scope, vector<string> const& names, vector<std::string> const& delimiters, bool noUsing)
{
	vector<Scope*> scopes;
	for (Scope* current = const_cast<Scope*>(&scope);
	     current; current = current->getParent())
	{
		if(current->isRoot() && scopes.size() != 0)
			break;
		if (Scope* descendant = getDescendant(*current, names, delimiters))
			scopes.push_back(descendant);
	}
	if(!noUsing)
	{
		vector<NamespaceScope*> namespaces = lookupUsingNamespaces(scope);
		for(vector<NamespaceScope*>::iterator it = namespaces.begin();
			it != namespaces.end(); ++it)
		{
			if (Scope* descendant = getDescendant(**it, names, delimiters))
				scopes.push_back(descendant);
		}
	}
	return scopes;
}

vector<Scope*> ZScript::lookupUsingScopes(Scope const& scope, vector<string> const& names, vector<std::string> const& delimiters)
{
	vector<Scope*> scopes;
	vector<NamespaceScope*> namespaces = lookupUsingNamespaces(scope);
	for(vector<NamespaceScope*>::iterator it = namespaces.begin();
		it != namespaces.end(); ++it)
	{
		if (Scope* descendant = getDescendant(**it, names, delimiters))
			scopes.push_back(descendant);
	}
	return scopes;
}

RootScope* ZScript::getRoot(Scope const& scope)
{
	Scope* current = const_cast<Scope*>(&scope);
	while (Scope* parent = current->getParent())
		current = parent;
	return dynamic_cast<RootScope*>(current);
}

// Lookup

DataType const* ZScript::lookupDataType(
	Scope const& scope, string const& name, ASTExprIdentifier& host, CompileErrorHandler* errorHandler, bool isTypedefCheck, bool forceSkipUsing)
{
	DataType const* type = NULL;
	Scope const* current = &scope;
	for (; current; current = current->getParent())
	{
		DataType const* temp = current->getLocalDataType(name);
		if(!type)
		{
			//Only continue if this var was found at the file scope or higher.
			if(current->isFile() || current->isRoot())
				type = temp;
			else if(temp)
				return temp;
		}
		else if(temp)
		{
			//Don't give a duplication warning on RootScope! -V
			if(current->isRoot())
				break;
			if(type->compare(*temp))
			{
				if (!isTypedefCheck && errorHandler)
					errorHandler->handleError(CompileError::TooManyType(&host, name));
				return NULL;
			}
		}
		if(isTypedefCheck && !current->isFile()) return type; //Only check current scope, and root for file, for typedefs
	}
	if(host.noUsing || forceSkipUsing || isTypedefCheck) return type; //End early
	vector<NamespaceScope*> namespaces = lookupUsingNamespaces(scope);
	for(vector<NamespaceScope*>::iterator it = namespaces.begin();
		it != namespaces.end(); ++it)
	{
		NamespaceScope* nsscope = *it;
		DataType const* temp = nsscope->getLocalDataType(name);
		if(!type)
			type = temp;
		else if(temp)
		{
			if(type->compare(*temp))
			{
				if (errorHandler)
					errorHandler->handleError(CompileError::TooManyType(&host, name));
				return NULL;
			}
		}
	}
	return type;
}

DataType const* ZScript::lookupDataType(
	Scope const& scope, ASTExprIdentifier& host, CompileErrorHandler* errorHandler, bool isTypedefCheck)
{
	vector<string> names = host.components;
	if (names.size() == 0)
		return NULL;
	else if (names.size() == 1)
		return lookupDataType(scope, names[0], host, errorHandler, isTypedefCheck);
	vector<string> childNames(names.begin(), --names.end());
	if (Scope* child = lookupScope(scope, childNames, host.delimiters, host.noUsing, host, errorHandler))
		return lookupDataType(*child, names.back(), host, errorHandler, isTypedefCheck, true); //lookupScope() handles UsingNamespaces; don't allow using to occur again! -V

	return NULL;
}

ParserScriptType ZScript::lookupScriptType(Scope const& scope, string const& name)
{
	if (auto type = ParserHelper::getScriptType(name); type != ParserScriptType::invalid)
		return type;

	for (Scope const* current = &scope;
	     current; current = current->getParent())
		if (std::optional<ParserScriptType> type = current->getLocalScriptType(name))
			return *type;
	return ParserScriptType::invalid;
}

ZClass* ZScript::lookupClass(Scope const& scope, string const& name)
{
	for (Scope const* current = &scope;
	     current; current = current->getParent())
		if (ZClass* klass = current->getLocalClass(name))
			return klass;
	return NULL;
}

static Datum* _lookupDatum(Scope& scope, std::string const& name, ASTExprIdentifier& host, CompileErrorHandler* errorHandler, bool forceSkipUsing, bool trimScriptLocal, bool trimClassLocal, bool* trimmed_match)
{
	Datum* datum = NULL;
	Scope const* current = &scope;
	for (; current; current = current->getParent())
	{
		Datum* temp = current->getLocalDatum(name);
		if (temp && !temp->is_static)
		{
			bool trim = false;
			if (trimScriptLocal && current->isScript())
				trim = true;
			else if (trimClassLocal && current->isClass())
				trim = true;
			
			if (trim)
			{
				if (trimmed_match)
					*trimmed_match = true;
				temp = nullptr;
			}
		}
		if (!temp && current->isClass() && trimClassLocal && trimmed_match)
		{
			if (current->getClassScope()->getClassVar(name))
				*trimmed_match = true;
		}
		
		if(!datum)
		{
			//Only continue if this var was found at the file scope or higher.
			if(current->isFile() || current->isRoot())
				datum = temp;
			else if(temp)
				return temp;
		}
		else if(temp)
		{
			//Don't give a duplication warning on RootScope! -V
			if(current->isRoot())
				break;
			if(&datum != &temp)
				errorHandler->handleError(CompileError::TooManyVar(&host, name));
		}
	}
	if(host.noUsing || forceSkipUsing) return datum; //End early
	vector<NamespaceScope*> namespaces = lookupUsingNamespaces(scope);
	for(vector<NamespaceScope*>::iterator it = namespaces.begin();
		it != namespaces.end(); ++it)
	{
		NamespaceScope* nsscope = *it;
		Datum* temp = nsscope->getLocalDatum(name);
		if(!datum)
			datum = temp;
		else if(temp)
		{
			if(&datum != &temp)
				errorHandler->handleError(CompileError::TooManyVar(&host, name));
		}
	}
	return datum;
}

Datum* ZScript::lookupDatum(Scope& scope, ASTExprIdentifier& host, CompileErrorHandler* errorHandler, bool* trimmed_match, bool forceNoTrim)
{
	vector<string> names = host.components;
	if (names.size() == 0)
		return NULL;
	else if (names.size() == 1)
	{
		bool trim_script = true, trim_class = true;
		if (forceNoTrim)
		{
			trim_script = false;
			trim_class = false;
		}
		else
		{
			if (auto* func_scope = scope.getFunctionScope();
				func_scope && func_scope->function.getFlag(FUNCFLAG_STATIC))
				;
			else if (scope.getScriptScope())
				trim_script = false;
			else if (scope.getClassScope())
				trim_class = false;
		}
		return _lookupDatum(scope, names[0], host, errorHandler, false, trim_script, trim_class, trimmed_match);
	}
	vector<string> childNames(names.begin(), --names.end());
	if (Scope* child = lookupScope(scope, childNames, host.delimiters, host.noUsing, host, errorHandler))
	{
		bool trim = !forceNoTrim;
		// lookupScope() handles UsingNamespaces; don't allow using to occur again! -Em
		return _lookupDatum(*child, names.back(), host, errorHandler, true, trim, trim, trimmed_match);
	}

	return NULL;
}

UserClassVar* ZScript::lookupClassVars(Scope& scope, ASTExprIdentifier& host, CompileErrorHandler*)
{
	vector<string> names = host.components;
	if (names.size() != 1)
		return nullptr;
	ClassScope* cscope = scope.getClassScope();
	if(!cscope) return nullptr;
	return cscope->getClassVar(names[0]);
}

Function* ZScript::lookupGetter(Scope const& scope, string const& name)
{
	for (Scope const* current = &scope;
	     current; current = current->getParent())
		if (Function* getter = current->getLocalGetter(name))
			return getter;
	return NULL;
}

Function* ZScript::lookupSetter(Scope const& scope, string const& name)
{
	for (Scope const* current = &scope;
	     current; current = current->getParent())
		if (Function* setter = current->getLocalSetter(name))
			return setter;
	return NULL;
}

vector<Function*> ZScript::lookupFunctions(Scope& scope, string const& name,
	vector<DataType const*> const& parameterTypes, bool noUsing, bool isClass,
	bool skipParamCheck, Scope const* caller_scope, bool* static_trim)
{
	if(!caller_scope) caller_scope = &scope;
	set<Function*> functions;
	Scope const* current = &scope;
	bool trim_scripts = false;
	if (auto* func_scope = caller_scope->getFunctionScope())
		if (func_scope->function.getFlag(FUNCFLAG_STATIC))
			trim_scripts = true;
	bool foundFile = false;
	//Standard lookup loop
	for (; current; current = current->getParent())
	{
		if((current->isFile() || current->isRoot()) && !foundFile)
		{
			if(!functions.empty())
				noUsing = true;
		}
		if(current->isFile())
			foundFile = true;
		vector<Function*> currentFunctions = current->getLocalFunctions(name);
		if (!skipParamCheck)
			trimBadFunctions(currentFunctions, parameterTypes, caller_scope, !isClass, trim_scripts, static_trim);
		functions.insert(currentFunctions.begin(), currentFunctions.end());
	}
	if(!noUsing)
	{
		vector<NamespaceScope*> namespaces = lookupUsingNamespaces(scope);
		for(vector<NamespaceScope*>::iterator it = namespaces.begin();
			it != namespaces.end(); ++it)
		{
			NamespaceScope* nsscope = *it;
			vector<Function*> currentFunctions = nsscope->getLocalFunctions(name);
			if (!skipParamCheck)
				trimBadFunctions(currentFunctions, parameterTypes, caller_scope, !isClass, trim_scripts, static_trim);
			functions.insert(currentFunctions.begin(), currentFunctions.end());
		}
		current = &scope;
	}
	return vector<Function*>(functions.begin(), functions.end());
}

vector<Function*> ZScript::lookupFunctions(
		Scope& scope, vector<string> const& names, vector<string> const& delimiters,
		vector<DataType const*> const& parameterTypes, bool noUsing, bool isClass, bool skipParamCheck,
		Scope const* caller_scope, bool* static_trim)
{
	if(!caller_scope) caller_scope = &scope;
	if (names.size() == 0)
		return vector<Function*>();
	else if (names.size() == 1)
		return lookupFunctions(scope, names[0], parameterTypes, noUsing, isClass, skipParamCheck, caller_scope, static_trim);

	vector<Function*> functions;
	string const& name = names.back();

	vector<string> ancestry(names.begin(), --names.end());
	vector<Scope*> scopes = lookupScopes(scope, ancestry, delimiters, true); //Don't include using scopes
	vector<Scope*> usingScopes = lookupUsingScopes(scope, ancestry, delimiters); //get ONLY using scopes
	//Check all non-using scopes for valid function matches
	bool foundFile = false;
	for (vector<Scope*>::const_iterator it = scopes.begin();
	     it != scopes.end(); ++it)
	{
		Scope& current = **it;
		if(current.isFile() || (current.isRoot() && !foundFile))
		{
			if(!functions.empty()) noUsing = true; //If there are local matches, don't check using
		}
		if(current.isFile()) foundFile = true;
		vector<Function*> currentFunctions = current.getLocalFunctions(name);
		if (!skipParamCheck)
			trimBadFunctions(currentFunctions, parameterTypes, caller_scope, !isClass, true, static_trim);
		functions.insert(functions.end(),
		                 currentFunctions.begin(), currentFunctions.end());
	}
	if(!noUsing)
	{
		//Check using functions
		for (vector<Scope*>::const_iterator it = usingScopes.begin();
			 it != usingScopes.end(); ++it)
		{
			Scope& current = **it;
			vector<Function*> currentFunctions = current.getLocalFunctions(name);
			if (!skipParamCheck)
				trimBadFunctions(currentFunctions, parameterTypes, caller_scope, !isClass, true, static_trim);
			functions.insert(functions.end(),
							 currentFunctions.begin(), currentFunctions.end());
		}
	}

	return functions;
}

UserClass* ZScript::lookupClass(Scope& scope, string const& name, bool noUsing)
{
	set<Function*> functions;
	Scope const* current = &scope;
	bool foundFile = false;
	ClassScope* cscope = nullptr;
	Scope* tscope = nullptr;
	//Standard lookup loop
	for (; current; current = current->getParent())
	{
		tscope = current->getChild(name);
		if(tscope && tscope->isClass())
		{
			cscope = static_cast<ClassScope*>(tscope);
			return &cscope->user_class;
		}
	}
	if(!noUsing)
	{
		vector<NamespaceScope*> namespaces = lookupUsingNamespaces(scope);
		for(vector<NamespaceScope*>::iterator it = namespaces.begin();
			it != namespaces.end(); ++it)
		{
			NamespaceScope* nsscope = *it;
			tscope = nsscope->getChild(name);
			if(tscope && tscope->isClass())
			{
				cscope = static_cast<ClassScope*>(tscope);
				return &cscope->user_class;
			}
		}
		current = &scope;
	}
	return nullptr;
}

UserClass* ZScript::lookupClass(Scope& scope, vector<string> const& names,
	vector<string> const& delimiters, bool noUsing)
{
	if (names.size() == 0)
		return nullptr;
	else if (names.size() == 1)
		return lookupClass(scope, names[0], noUsing);
	
	string const& name = names.back();
	vector<string> ancestry(names.begin(), --names.end());
	vector<Scope*> scopes = lookupScopes(scope, ancestry, delimiters, true); //Don't include using scopes
	vector<Scope*> usingScopes = lookupUsingScopes(scope, ancestry, delimiters); //get ONLY using scopes
	//Check all non-using scopes for valid function matches
	bool foundFile = false;
	ClassScope* cscope = nullptr;
	Scope* tscope = nullptr;
	for (vector<Scope*>::const_iterator it = scopes.begin();
	     it != scopes.end(); ++it)
	{
		Scope& current = **it;
		
		tscope = current.getChild(name);
		if(tscope && tscope->isClass())
		{
			cscope = static_cast<ClassScope*>(tscope);
			return &cscope->user_class;
		}
	}
	if(!noUsing)
	{
		//Check using functions
		for (vector<Scope*>::const_iterator it = usingScopes.begin();
			 it != usingScopes.end(); ++it)
		{
			Scope& current = **it;
			
			tscope = current.getChild(name);
			if(tscope && tscope->isClass())
			{
				cscope = static_cast<ClassScope*>(tscope);
				return &cscope->user_class;
			}
		}
	}

	return nullptr;
}

// For a templated class (ex: `class stack<T>`), returns the type its member
// function signatures should bind T to: the receiver type's bound template
// argument, or `untyped` (so plain `stack` behaves as `stack<untyped>`).
static DataType const* classTemplateBoundType(DataType const* receiver_type)
{
	if (receiver_type)
	{
		DataType const* mut = receiver_type->isConstant() ? receiver_type->getMutType() : receiver_type;
		if (auto custom = dynamic_cast<DataTypeCustom const*>(mut))
			if (auto bound = custom->getBoundType())
				return bound;
	}
	return &DataType::UNTYPED;
}

// Instantiates the signatures of a templated class's member functions, binding the
// class's template types from the receiver's type (see classTemplateBoundType).
static void applyClassTemplates(UserClass const& user_class, vector<Function*>& functions, DataType const* receiver_type)
{
	if (user_class.template_types.empty())
		return;

	DataType const* bound = classTemplateBoundType(receiver_type);
	vector<DataType const*> bound_ts = {bound};
	for (auto& function : functions)
	{
		if (function->node && !function->node->template_types.empty() && function->node->templates.empty())
			function = function->apply_templ_func(bound_ts);
	}
}

vector<Function*> ZScript::lookupConstructors(UserClass const& user_class, vector<DataType const*> const& parameterTypes, Scope const* scope, DataType const* receiver_type)
{
	vector<Function*> functions = user_class.getScope().getConstructors();
	applyClassTemplates(user_class, functions, receiver_type);
	trimBadFunctions(functions, parameterTypes, scope, false, true);
	return functions;
}
vector<Function*> ZScript::lookupClassFuncs(UserClass const& user_class,
	std::string const& name, vector<DataType const*> const& parameterTypes, Scope const* scope, bool ignoreParams, DataType const* receiver_type)
{
	vector<Function*> functions = user_class.getScope().getLocalFunctions(name);
	applyClassTemplates(user_class, functions, receiver_type);
	if (!ignoreParams)
		trimBadFunctions(functions, parameterTypes, scope, false, true);
	for (vector<Function*>::iterator it = functions.begin();
		 it != functions.end();)
	{
		Function& function = **it;
		if(function.getFlag(FUNCFLAG_STATIC))
		{
			it = functions.erase(it);
			continue;
		}
		else ++it;
	}
	return functions;
}

#define APPLY_TEMPLATE_RET_NA 0
#define APPLY_TEMPLATE_RET_APPLIED 1
#define APPLY_TEMPLATE_RET_UNSATISFIABLE 2


static bool match_tmpl_type(DataTypeTemplate const& tmpl_ty, DataType const& check)
{
	if(tmpl_ty == check)
		return true;
	if(check.isArray())
	{
		DataTypeArray const& arrty = static_cast<DataTypeArray const&>(check);
		if(tmpl_ty == arrty.getBaseType())
			return true;
	}
	return false;
}
// If `param` is a class template bound to `tmpl_ty` (ex: `stack<T>`), possibly
// inside arrays, returns how many array layers wrap it.
static std::optional<int> match_class_tmpl_type(DataTypeTemplate const& tmpl_ty, DataType const& param)
{
	int depth = 0;
	DataType const* ty = &param;
	while (auto arr = dynamic_cast<DataTypeArray const*>(ty))
	{
		ty = &arr->getElementType();
		++depth;
	}
	auto custom = dynamic_cast<DataTypeCustom const*>(ty);
	if (custom && custom->getBoundType() && *custom->getBoundType() == tmpl_ty)
		return depth;
	return std::nullopt;
}

// The type a class template parameter (ex: `stack<T>`) binds T to for the argument
// type `arg`, or nullptr if the argument is not that class.
static DataType const* bind_class_tmpl_type(DataType const& param, int depth, DataType const& arg)
{
	if (arg.isUntyped())
		return &DataType::UNTYPED;

	DataType const* ty = &arg;
	for (int q = 0; q < depth; ++q)
	{
		auto arr = dynamic_cast<DataTypeArray const*>(ty);
		if (!arr)
			return nullptr;
		ty = &arr->getElementType();
	}
	if (ty->isConstant())
		ty = ty->getMutType();

	auto custom = dynamic_cast<DataTypeCustom const*>(ty);
	if (!custom || !custom->getUsrClass() || custom->getUsrClass() != param.getUsrClass())
		return nullptr;
	// The plain class (ex: `stack`) is the same as binding `untyped`.
	if (auto bound = custom->getBoundType())
		return bound;
	return &DataType::UNTYPED;
}

// Binds a template type to an argument's type `el_type`, or checks the argument against
// the type already bound (`bound_t`). For an array parameter, it's the argument's element
// type `target_depth` arrays deep that binds (or its base type with legacy array casts;
// an untyped argument binds `untyped`). Returns false if the argument can't bind.
static bool bind_tmpl_arg(DataType const*& bound_t, DataType const* el_type,
	bool param_is_array, int target_depth, bool allowDeprecatedArrayCast)
{
	if (param_is_array)
	{
		if(el_type->isUntyped())
			el_type = &DataType::UNTYPED;
		else if (allowDeprecatedArrayCast)
			el_type = &el_type->getBaseType();
		else
		{
			if(target_depth > el_type->getArrayDepth())
				return false;

			for(int q = 0; q < target_depth; ++q)
				el_type = &static_cast<const DataTypeArray*>(el_type)->getElementType();
		}
	}
	// The argument's const-ness belongs to the caller's variable, not to T
	// (ex: passing a constant shouldn't make T's locals constant).
	if (el_type->isConstant())
		el_type = el_type->getMutType();

	if (!bound_t)
	{
		bound_t = el_type;
		return true;
	}
	return el_type->canCastTo(*bound_t, false);
}

// A template type binds to the first argument given for it, and the rest must cast to
// that. But an enum can be cast to a number and not the other way around, so a leading
// enum value would reject every number after it (ex: `Min(SOME_ENUM, 5)`). For that case,
// returns the type of the first plain value given for the template type instead - the
// type that would have been bound were the enum values not in front. Otherwise nullptr.
//
// Only arguments for a plain `T` parameter count. A type bound from an array or a class
// (ex: `T[]`, `stack<T>`) describes what those hold, and must not be widened.
static DataType const* tmpl_type_past_leading_enum(
	Function* function,
	DataTypeTemplate const& tmpl_ty,
	std::vector<DataType const *> const &parameter_types,
	size_t num_params)
{
	DataType const* leading_enum = nullptr;
	// Returns the type to bind, or nullptr to keep looking. Sets `done` to stop.
	bool done = false;
	auto visit = [&](DataType const* arg, bool plain) -> DataType const*
	{
		if (arg->isConstant())
			arg = arg->getMutType();
		if (!leading_enum)
		{
			if (plain && arg->isEnum())
				leading_enum = arg;
			else
				done = true;
			return nullptr;
		}
		if (!plain || arg->isEnum() || arg->isUntyped())
			return nullptr;
		done = true;
		return leading_enum->canCastTo(*arg, false) ? arg : nullptr;
	};

	for (size_t i = 0; i < num_params && !done; ++i)
	{
		auto ty = function->paramTypes[i];
		bool direct = match_tmpl_type(tmpl_ty, *ty);
		if (!direct && !match_class_tmpl_type(tmpl_ty, *ty))
			continue; // Not a parameter of this template type.
		bool plain = direct && !ty->isArray();
		if (auto result = visit(parameter_types[i], plain))
			return result;
	}

	if (!done && function->getFlag(FUNCFLAG_VARARGS))
	{
		auto last_param_type = function->paramTypes.back();
		if (match_tmpl_type(tmpl_ty, *last_param_type))
		{
			// Variadic arguments are wrapped in an array, so `...T[]` takes plain values.
			bool plain = last_param_type->getArrayDepth() == 1;
			for (size_t i = num_params; i < parameter_types.size() && !done; ++i)
				if (auto result = visit(parameter_types[i], plain))
					return result;
		}
	}

	return nullptr;
}

// Applies a function's template types to the provided parameter types, and sets
// the out-param `out_resolved_function` to the derived result if a match is successful.
// Returns APPLY_TEMPLATE_RET_UNSATISFIABLE if the template types could not be satisfied.
// If no template types in the function signature, then returns APPLY_TEMPLATE_RET_NA.
//
// Future work: Templated return types with no associated template param types have nothing
// to bound T to, so we can't do that right now. We could someday if we allow bounding T in
// a call expression (ex: someFunc<T>())
static int applyTemplateTypes(
    Function* function,
    std::vector<DataType const *> const &parameter_types,
	size_t num_params,
    Function** out_resolved_function,
	bool allowDeprecatedArrayCast)
{
	if(!function->node || function->node->templates.empty())
		return APPLY_TEMPLATE_RET_NA;
	
	auto const& tys = function->node->template_types;
	auto num_templates = tys.size();
	
	vector<DataType const*> bound_ts;
	
	for(uint tmpl_id = 0; tmpl_id < num_templates; ++tmpl_id)
	{
		auto& tmpl_ty = *tys[tmpl_id].get();
		const DataType* bound_t = tmpl_type_past_leading_enum(function, tmpl_ty, parameter_types, num_params);
		for (size_t i = 0; i < num_params; ++i)
		{
			auto ty = function->paramTypes[i];
			DataType const* el_type = parameter_types[i];
			bool param_is_array = false;
			if(!match_tmpl_type(tmpl_ty, *ty))
			{
				auto class_depth = match_class_tmpl_type(tmpl_ty, *ty);
				if (!class_depth)
					continue;

				el_type = bind_class_tmpl_type(*ty, *class_depth, *el_type);
				if (!el_type)
					return APPLY_TEMPLATE_RET_UNSATISFIABLE;
			}
			else
				param_is_array = ty->isArray();

			if (!bind_tmpl_arg(bound_t, el_type, param_is_array, ty->getArrayDepth(), allowDeprecatedArrayCast))
				return APPLY_TEMPLATE_RET_UNSATISFIABLE;
		}
		
		if (function->getFlag(FUNCFLAG_VARARGS))
		{
			auto last_param_type = function->paramTypes.back();
			if(match_tmpl_type(tmpl_ty, *last_param_type))
			{
				auto target_depth = last_param_type->getArrayDepth()-1; //-1 because vargs adds a layer of array around the params
				// Legacy array arguments are not accepted for the variadic parameters.
				for (size_t i = num_params; i < parameter_types.size(); ++i)
				{
					if (!bind_tmpl_arg(bound_t, parameter_types[i], last_param_type->isArray(), target_depth, false))
						return APPLY_TEMPLATE_RET_UNSATISFIABLE;
				}
			}
		}
		
		if (!bound_t)
			return APPLY_TEMPLATE_RET_UNSATISFIABLE;
		bound_ts.push_back(bound_t);
	}

	//Returns an existing matching function, or creates a new one, memory managed -Em
	*out_resolved_function = function->apply_templ_func(bound_ts);
	if (!*out_resolved_function)
		return APPLY_TEMPLATE_RET_UNSATISFIABLE;

	return APPLY_TEMPLATE_RET_APPLIED;
}

static bool trimBadFunctionsCheck(std::vector<DataType const*> const& parameterTypes, Function* function, bool allowDeprecatedArrayCast, int lowsize, bool user_vargs)
{
	auto targetSize = parameterTypes.size();

	for (size_t i = 0; i < lowsize; ++i)
	{
		if (!parameterTypes[i]->canCastTo(*function->paramTypes[i], allowDeprecatedArrayCast))
		{
			return false;
		}
	}

	if (user_vargs && lowsize < targetSize)
	{
		auto& vargty = static_cast<DataTypeArray const*>(function->paramTypes.back())->getElementType();
		for(size_t i = lowsize; i < targetSize; ++i)
		{
			if (!parameterTypes[i]->canCastTo(vargty, allowDeprecatedArrayCast))
			{
				return false;
			}
		}
	}

	return true;
}

static inline void trimBadFunctions(std::vector<Function*>& functions,
	std::vector<DataType const*> const& parameterTypes,
	Scope const* caller_scope, bool trimClasses, bool trimScripts,
	bool* static_trim)
{
	using namespace ZScript;
	std::vector<Function*> viable_functions;
	int legacy_arrays_opt = *lookupOption(caller_scope, CompileOption::OPT_LEGACY_ARRAYS);
	bool any_from_type_template = false;

	// Filter out invalid functions.
	for (auto function : functions)
	{
		if (function->getFlag(FUNCFLAG_NIL))
		{
			continue;
		}
		bool vargs = function->getFlag(FUNCFLAG_VARARGS);
		bool user_vargs = vargs && !function->isInternal();
		
		auto targetSize = parameterTypes.size();
		auto maxSize = function->paramTypes.size() - (user_vargs ? 1 : 0);
		auto minSize = maxSize - function->numOptionalParams;
		// Match against parameter count, including optional params.
		if (minSize > targetSize || (!vargs && maxSize < targetSize))
		{
			continue;
		}
		auto lowsize = zc_min(maxSize, parameterTypes.size());
		// Check parameter types.
		bool parametersMatch = true;
		if (function->getFlag(FUNCFLAG_NOCAST)) //no casting params
		{
			// TODO: remove this branch?
			Scope* scope = function->getInternalScope();
			for (size_t i = 0; i < lowsize; ++i)
			{
				if (getNaiveType(*parameterTypes[i],scope)
					!= getNaiveType(*function->paramTypes[i],scope))
				{
					parametersMatch = false;
					break;
				}
				else if(parameterTypes[i]->getArrayDepth() != function->paramTypes[i]->getArrayDepth())
				{
					parametersMatch = false;
					break;
				}
			}
			if(user_vargs && lowsize < targetSize)
			{
				auto& vargty = getNaiveType(*function->paramTypes.back(),scope);
				for(size_t i = lowsize; i < targetSize; ++i)
				{
					if(getNaiveType(*parameterTypes[i],scope) != vargty)
					{
						parametersMatch = false;
						break;
					}
					else if(parameterTypes[i]->getArrayDepth() != vargty.getArrayDepth())
					{
						parametersMatch = false;
						break;
					}
				}
			}
		}
		else
		{
			// Returns the function (or the template instantiation) if the parameters
			// match. Each attempt binds templates from the original function.
			auto try_match = [&](bool allowDeprecatedArrayCast) -> Function* {
				Function* resolved_function = function;
				int apply_ret = applyTemplateTypes(function, parameterTypes, lowsize, &resolved_function, allowDeprecatedArrayCast);
				if (apply_ret == APPLY_TEMPLATE_RET_UNSATISFIABLE)
					return nullptr;
				assert(resolved_function);
				return trimBadFunctionsCheck(parameterTypes, resolved_function, allowDeprecatedArrayCast, lowsize, user_vargs) ? resolved_function : nullptr;
			};
			Function* matched = try_match(false);
			if (!matched && legacy_arrays_opt)
				matched = try_match(true);
			parametersMatch = matched != nullptr;
			if (matched)
				function = matched;
		}
		if (!parametersMatch)
			continue;
		
		if (!function->getFlag(FUNCFLAG_STATIC))
		{
			bool trim = false;
			if (trimClasses && function->getInternalScope()->getClassScope())
				trim = true;
			else if (trimScripts && function->getInternalScope()->getScriptScope())
				trim = true;
			if (trim)
			{
				if (static_trim)
					*static_trim = true;
				continue;
			}
		}
		viable_functions.push_back(function);
	}

	for (auto function : viable_functions)
	{
		if (function->isFromTypeTemplate)
		{
			any_from_type_template = true;
			break;
		}
	}

	functions = viable_functions;
	if (!any_from_type_template || functions.size() == 0)
		return;

	bool any_not_from_type_template = false;
	for (auto it = functions.begin(); it != functions.end(); it++)
	{
		if (!(*it)->isFromTypeTemplate)
		{
			any_not_from_type_template = true;
			break;
		}
	}

	if (any_not_from_type_template)
	{
		// Ignore templated functions if any non-templated function matched.
		for (auto it = functions.begin(); it != functions.end();)
		{
			if ((*it)->isFromTypeTemplate)
				it = functions.erase(it);
			else ++it;
		}
		return;
	}
	
	//else, filter templates by array-depth specificity
	optional<int32_t> min_arr_depth;
	for (auto it = functions.begin(); it != functions.end(); it++)
	{
		Function& func = **it;
		auto depth = 0;
		for(auto& ty : func.templ_bound_ts)
			depth += ty->getArrayDepth();
		if(!min_arr_depth || depth < *min_arr_depth)
			min_arr_depth = depth;
	}
	for (auto it = functions.begin(); it != functions.end();)
	{
		Function& func = **it;
		auto depth = 0;
		for(auto& ty : func.templ_bound_ts)
			depth += ty->getArrayDepth();
		if (depth > *min_arr_depth)
			it = functions.erase(it);
		else ++it;
	}
}

std::optional<int32_t> ZScript::lookupOption(Scope const& scope, CompileOption option)
{
	if (!option.isValid()) return std::nullopt;
	for (Scope const* current = &scope; current;)
	{
		CompileOptionSetting setting = current->getLocalOption(option);
		if (setting == CompileOptionSetting::Inherit)
		{
			if (current->lexical_options_scope)
			{
				CompileOptionSetting ns_setting = current->getParent()->getLocalOption(option);
				if (ns_setting == CompileOptionSetting::Default)
					return *option.getDefault();
				if (ns_setting != CompileOptionSetting::Inherit)
					return ns_setting.getValue();

				current = current->lexical_options_scope;
				continue;
			}

			current = current->getParent();
			continue;
		}

		if (setting == CompileOptionSetting::Default)
			return *option.getDefault();

		return *setting.getValue();
	}

	return *option.getDefault();
}
std::optional<int32_t> ZScript::lookupOption(Scope const* scope, CompileOption option)
{
	if (!option.isValid()) return std::nullopt;
	for (Scope const* current = scope;
	     current; current = current->getParent())
	{
		CompileOptionSetting setting = current->getLocalOption(option);
		if (setting == CompileOptionSetting::Inherit) continue;
		if (setting == CompileOptionSetting::Default)
			return *option.getDefault();
		return *setting.getValue();
	}
	return *option.getDefault();
}

vector<NamespaceScope*> ZScript::lookupUsingNamespaces(Scope const& scope)
{
	Scope* first = const_cast<Scope*>(&scope);
	Scope* current = first;
	set<NamespaceScope*> namespaceSet;
	bool foundFile = false;
	for (; current; current = current->getParent())
	{
		if(current->isRoot()) break; //Don't check RootScope here!
		vector<NamespaceScope*> currentNamespaces = current->getUsingNamespaces();
		namespaceSet.insert(currentNamespaces.begin(), currentNamespaces.end());
		if(current->isFile())
		{
			foundFile = true;
			break; //Don't go to parent file!
		}
	}
	if (!first->getFile())
		return {};
	if(!foundFile && !first->isRoot()) //Get the file this is in, if it was not found through the looping. (i.e. this is within a namespace) - Also, don't get this for root. That crashes. -V
	{
		vector<NamespaceScope*> currentNamespaces = first->getFile()->getUsingNamespaces();
		namespaceSet.insert(currentNamespaces.begin(), currentNamespaces.end());
	}
	//Get `always using` things
	vector<NamespaceScope*> currentNamespaces = getRoot(*first)->getUsingNamespaces();
	namespaceSet.insert(currentNamespaces.begin(), currentNamespaces.end());
	vector<NamespaceScope*> result(namespaceSet.begin(), namespaceSet.end());
	return result;
}

// Stack

bool ZScript::isStackRoot(Scope const& scope)
{
	return scope.getRootStackSize().has_value();
}

std::optional<int32_t> ZScript::lookupStackOffset(
		Scope const& scope, Datum const& datum)
{
	Scope* s = const_cast<Scope*>(&scope);
	while (s)
	{
		if (std::optional<int32_t> offset = s->getLocalStackOffset(datum))
			return offset;

		if (isStackRoot(*s)) return std::nullopt;

		s = s->getParent();
	}
	return std::nullopt;
}

bool ZScript::eraseDatum(Scope const& scope, Datum& datum)
{
	Scope* s = const_cast<Scope*>(&scope);
	while (s)
	{
		if (s->getLocalStackOffset(datum))
			if(s->remove(datum))
				return true;

		if (isStackRoot(*s)) return false;

		s = s->getParent();
	}
	return false;
}

std::optional<int32_t> ZScript::lookupStackSize(Scope const& scope)
{
	Scope* s = const_cast<Scope*>(&scope);
	while (s)
	{
		if (std::optional<int32_t> size = s->getRootStackSize())
			return size;

		s = s->getParent();
	}
	return std::nullopt;
}

std::optional<int32_t> ZScript::lookupStackPosition(
		Scope const& scope, Datum const& datum)
{
	std::optional<int32_t> offset = lookupStackOffset(scope, datum);
	std::optional<int32_t> size = lookupStackSize(scope);
	if (offset && size)
		return *size - 1 - *offset;
	return std::nullopt;
}

// Get all in branch

vector<Function*> ZScript::getFunctionsInBranch(Scope const& scope)
{
	typedef vector<Function*> (Scope::*Call)() const;
	Call call = static_cast<Call>(&Scope::getLocalFunctions);
	return getInBranch<Function*>(scope, call, true);
}

////////////////////////////////////////////////////////////////
// Basic Scope

BasicScope::BasicScope(Scope* parent, FileScope* parentFile)
	: Scope(parent->getTypeStore()), stackDepth_(parent->getLocalStackDepth()), parent_(parent),
	  parentFile_(parentFile),
	  defaultOption_(CompileOptionSetting::Inherit)
{}

BasicScope::BasicScope(Scope* parent, FileScope* parentFile, string const& name)
	: Scope(parent->getTypeStore(), name), stackDepth_(parent->getLocalStackDepth()), parent_(parent),
	  parentFile_(parentFile),
	  defaultOption_(CompileOptionSetting::Inherit)
{}

BasicScope::BasicScope(TypeStore& typeStore)
	: Scope(typeStore), stackDepth_(0), parent_(NULL),
	  defaultOption_(CompileOptionSetting::Inherit)
{}

BasicScope::BasicScope(TypeStore& typeStore, string const& name)
	: Scope(typeStore, name), stackDepth_(0), parent_(NULL),
	  defaultOption_(CompileOptionSetting::Inherit)
{}

BasicScope::~BasicScope()
{
	deleteSeconds(children_);
	deleteElements(anonymousChildren_);
	deleteElements(anonymousData_);
	deleteSeconds(namedData_);
	deleteSeconds(getters_);
	deleteSeconds(setters_);
	deleteSeconds(functionsBySignature_);
}

// Inheritance

Scope* BasicScope::getChild(string const& name) const
{
	return find<Scope*>(children_, name).value_or(std::add_pointer<Scope>::type());
}

vector<Scope*> BasicScope::getChildren() const
{
	vector<Scope*> results = anonymousChildren_;
	appendElements(results, getSeconds<Scope*>(children_));
	return results;
}

template<typename T>
static T get_scope_type(Scope* current)
{
	while (current)
	{
		if (T ptr = dynamic_cast<T>(current))
			return ptr;
		current = current->getParent();
	}
	return nullptr;
}
template<typename T>
static T get_cscope_type(Scope const* current)
{
	while (current)
	{
		if (T ptr = dynamic_cast<T>(current))
			return ptr;
		current = current->getParent();
	}
	return nullptr;
}

ScriptScope* BasicScope::getScriptScope()
{
	return get_scope_type<ScriptScope*>(this);
}

ScriptScope const* BasicScope::getScriptScope() const
{
	return get_cscope_type<ScriptScope const*>((Scope const*)this);
}

ClassScope* BasicScope::getClassScope()
{
	return get_scope_type<ClassScope*>(this);
}

ClassScope const* BasicScope::getClassScope() const
{
	return get_cscope_type<ClassScope const*>((Scope const*)this);
}

FunctionScope* BasicScope::getFunctionScope()
{
	return get_scope_type<FunctionScope*>(this);
}

FunctionScope const* BasicScope::getFunctionScope() const
{
	return get_cscope_type<FunctionScope const*>((Scope const*)this);
}

int32_t BasicScope::useNamespace(vector<std::string> names, vector<std::string> delimiters, bool noUsing)
{
	if (names.size() == 1)
		return useNamespace(names[0], noUsing);
	NamespaceScope* namesp = NULL;
	int32_t numMatches = 0;

	string const& name = names.back();

	vector<string> ancestry(names.begin(), --names.end());
	vector<Scope*> scopes = lookupScopes(*this, ancestry, delimiters, noUsing); //lookupScopes handles usingNamespaces!
	for (vector<Scope*>::const_iterator it = scopes.begin();
	     it != scopes.end(); ++it)
	{
		Scope& current = **it;
		Scope* tmp = current.getChild(name);
		if(!tmp || !tmp->isNamespace()) continue;
		namesp = static_cast<NamespaceScope*>(tmp);
		++numMatches;
	}
	//
	if(namesp)
	{
		vector<NamespaceScope*> namespaces = lookupUsingNamespaces(*this);
		for(vector<NamespaceScope*>::iterator it = namespaces.begin();
			it != namespaces.end(); ++it)
		{
			if(*it == namesp) return -1; //Already using this namespace! -V
		}
	}
	if(!namesp) return 0;
	if(numMatches == 1)
		usingNamespaces.push_back(namesp);
	return numMatches;
}

int32_t BasicScope::useNamespace(std::string name, bool noUsing)
{
	NamespaceScope* namesp = NULL;
	int32_t numMatches = 0;
	if(Scope* scope = getRoot(*this)->getChild(name))
	{
		if(scope->isNamespace())
		{
			namesp = static_cast<NamespaceScope*>(scope);
			++numMatches;
		}
	}
	if(!isFile() && !isRoot())
	{
		if(Scope* scope = getChild(name))
		{
			if(scope->isNamespace())
			{
				namesp = static_cast<NamespaceScope*>(scope);
				++numMatches;
			}
		}
	}
	if(!noUsing)
	{
		vector<NamespaceScope*> namespaces = lookupUsingNamespaces(*this); //Lookup parent using namespaces as well! -V
		for(vector<NamespaceScope*>::iterator it = namespaces.begin();
			it != namespaces.end(); ++it)
		{
			NamespaceScope* scope = *it;
			if(namesp)
			{
				//Return -1 for duplicate namespaces
				if(&scope == &namesp) return -1;
			}
			if(Scope* scope2 = scope->getChild(name))
			{
				if(scope2->isNamespace())
				{
					namesp = static_cast<NamespaceScope*>(scope2);
					++numMatches;
				}
			}
		}
	}
	if(!numMatches) return 0;
	if(numMatches == 1)
		usingNamespaces.push_back(namesp);
	return numMatches;
}

// Lookup Local

DataType const* BasicScope::getLocalDataType(string const& name) const
{
	return find<DataType const*>(dataTypes_, name).value_or(std::add_pointer<DataType const>::type());
}

std::optional<ParserScriptType> BasicScope::getLocalScriptType(string const& name) const
{
	return find<ParserScriptType>(scriptTypes_, name);
}

ZClass* BasicScope::getLocalClass(string const& name) const
{
	return find<ZClass*>(classes_, name).value_or(std::add_pointer<ZClass>::type());
}

Datum* BasicScope::getLocalDatum(string const& name) const
{
	return find<Datum*>(namedData_, name).value_or(std::add_pointer<Datum>::type());
}

Function* BasicScope::getLocalGetter(string const& name) const
{
	return find<Function*>(getters_, name).value_or(std::add_pointer<Function>::type());
}

Function* BasicScope::getLocalSetter(string const& name) const
{
	return find<Function*>(setters_, name).value_or(std::add_pointer<Function>::type());
}

Function* BasicScope::getLocalFunction(
		FunctionSignature const& signature) const
{
	return find<Function*>(functionsBySignature_, signature).value_or(std::add_pointer<Function>::type());
}

vector<Function*> BasicScope::getLocalFunctions(string const& name) const
{
	return find<vector<Function*> >(functionsByName_, name)
		.value_or(vector<Function*>());
}

CompileOptionSetting BasicScope::getLocalOption(CompileOption option) const
{
	if (std::optional<CompileOptionSetting> setting =
	    	find<CompileOptionSetting>(options_, option))
		return *setting;
	return defaultOption_;
}

// Get All Local

vector<const ZScript::DataType*> BasicScope::getLocalDataTypes() const
{
	return getSeconds<const ZScript::DataType*>(dataTypes_);
}

vector<Datum*> BasicScope::getLocalData() const
{
	vector<Datum*> results = getSeconds<Datum*>(namedData_);
	appendElements(results, anonymousData_);
	return results;
}

vector<Function*> BasicScope::getLocalFunctions() const
{
	return getSeconds<Function*>(functionsBySignature_);
}

vector<Function*> BasicScope::getLocalGetters() const
{
	return getSeconds<Function*>(getters_);
}

vector<Function*> BasicScope::getLocalSetters() const
{
	return getSeconds<Function*>(setters_);
}

map<CompileOption, CompileOptionSetting> BasicScope::getLocalOptions() const
{
	return options_;
}

// Add

Scope* BasicScope::makeChild()
{
	Scope* child = new BasicScope(this, getFile());
	anonymousChildren_.push_back(child);
	return child;
}

Scope* BasicScope::makeChild(string const& name)
{
	if (find<Scope*>(children_, name)) return NULL;
	Scope* child = new BasicScope(this, getFile(), name);
	children_[name] = child;
	return child;
}

FileScope* BasicScope::makeFileChild(string const& filename)
{
	FileScope* child = new FileScope(this, filename);
	//parentFile_ for a FileScope should be the FileScope itself, but this cannot be done within the constructor.
	//Thus, `setFile()` must be called AFTER the constructor, to set this correctly. Not doing so causes invalid data, and crashes. -V
	child->setFile();
	anonymousChildren_.push_back(child);
	return child;
}

ScriptScope* BasicScope::makeScriptChild(Script& script)
{
	string name = script.getName();
	if (find<Scope*>(children_, name)) return NULL;
	ScriptScope* child = new ScriptScope(this, getFile(), script);
	children_[name] = child;
	return child;
}

ClassScope* BasicScope::makeClassChild(UserClass& user_class)
{
	string name = user_class.getName();
	if (find<Scope*>(children_, name)) return NULL;
	ClassScope* child = new ClassScope(this, getFile(), user_class);
	children_[name] = child;
	return child;
}

NamespaceScope* BasicScope::makeNamespaceChild(ASTNamespace& node)
{
	string name = node.getName();
	if (Scope* scope = getChild(name))
	{
		if(scope->isNamespace()) return static_cast<NamespaceScope*>(scope);
		else return NULL;
	}
	Namespace* namesp = new Namespace(node);
	NamespaceScope* result = new NamespaceScope(this, getFile(), namesp);
	namesp->setScope(result);
	children_[name] = result;
	return result;
}

FunctionScope* BasicScope::makeFunctionChild(Function& function)
{
	FunctionScope* child = new FunctionScope(this, getFile(), function);
	anonymousChildren_.push_back(child);
	return child;
}

DataType const* BasicScope::addDataType(
		string const& name, DataType const* type, AST*)
{
	if (find<DataType const*>(dataTypes_, name)) return NULL;
	type = typeStore_.getCanonicalType(*type);
	dataTypes_[name] = type;
	return type;
}

bool BasicScope::addScriptType(
	string const& name, ParserScriptType type, AST*)
{
	if (find<ParserScriptType>(scriptTypes_, name)) return false;
	scriptTypes_[name] = type;
	return true;
}

Function* BasicScope::addGetter(
		DataType const* returnType, string const& name,
		vector<DataType const*> const& paramTypes, vector<shared_ptr<const string>> const& paramNames, int32_t flags, AST*)
{
	if (find<Function*>(getters_, name)) return NULL;

	Function* fun = new Function(
			returnType, name, paramTypes, paramNames, ScriptParser::getUniqueFuncID(), flags);
	getters_[name] = fun;
	return fun;
}

Function* BasicScope::addSetter(
		DataType const* returnType, string const& name,
		vector<DataType const*> const& paramTypes, vector<shared_ptr<const string>> const& paramNames, int32_t flags, AST*)
{
	if (find<Function*>(setters_, name)) return NULL;

	Function* fun = new Function(
			returnType, name, paramTypes, paramNames, ScriptParser::getUniqueFuncID(), flags);
	setters_[name] = fun;
	return fun;
}

void BasicScope::addGetter(Function* func)
{
	string const& name = func->name;
	if(find<Function*>(getters_, name)) return;
	getters_[name] = func;
}
void BasicScope::addSetter(Function* func)
{
	string const& name = func->name;
	if(find<Function*>(setters_, name)) return;
	setters_[name] = func;
}

Function* BasicScope::addFunction(
		DataType const* returnType, string const& name,
		vector<DataType const*> const& paramTypes, vector<shared_ptr<const string>> const& paramNames, int32_t flags, ASTFuncDecl* node, CompileErrorHandler* handler, Scope* subscope)
{
	bool prototype = false;
	optional<int32_t> defRet;
	if(node)
	{
		prototype = node->prototype;
		if(prototype)
		{
			if(auto expr = node->defaultReturn.get())
				defRet = expr->getCompileTimeValue(handler, this);
		}
	}
	FunctionSignature signature(name, paramTypes);
	Function* foundFunc = NULL;
	std::optional<Function*> optFunc = find<Function*>(functionsBySignature_, signature);
	if(optFunc)
		foundFunc = *optFunc;
	else if(isFile() || isRoot())
	{
		std::optional<Function*> rootFunc = getRoot(*this)->getDescFuncBySig(signature);
		if(rootFunc)
			foundFunc = *rootFunc;
	}
	if (foundFunc)
	{
		if(foundFunc->prototype) //Prototype function declared
		{
			if(prototype) //Another identical prototype being declared
			{
				//Check default returns
				std::optional<int32_t> val = foundFunc->defaultReturn;
				if(!defRet || !val || (*defRet != *val)) //Different or erroring default returns
				{
					handler->handleError(CompileError::BadDefaultReturn(node, node->getName()));
					return NULL;
				}
				else //Same default return; disable duplicate prototype without error
				{
					node->disable();
					return NULL; //NULL return gives no error if 'node->prototype'
				}
			}
			else //Function can be replaced by the new implementation of the prototype definition
			{
				//Remove the unneeded prototype function
				removeFunction(foundFunc);
				//Disable the node which defined the prototype function, and nullify its pointer to the Function
				foundFunc->node->func = NULL;
				foundFunc->node->disable();
				//Delete the Function* to free memory
				delete foundFunc;
				//Continue to construct the new function
			}
		}
		else return NULL; //NULL return gives no error if 'node->prototype'
	}

	Function* fun = new Function(
			returnType, name, paramTypes, paramNames, ScriptParser::getUniqueFuncID(), flags, 0, prototype, defRet);
	if (node)
		fun->setFlags(node->getFlags());
	fun->node = node;
	if(!subscope)
		subscope = this;
	fun->setExternalScope(subscope);
	fun->setInternalScope(subscope->makeFunctionChild(*fun));
	if(node)
	{
		fun->numOptionalParams = node->optparams.size();
		initFunctionBinding(fun, handler);
	}

	functionsByName_[name].push_back(fun);
	functionsBySignature_[signature] = fun;
	return fun;
}
bool BasicScope::addAlias(Function* funcptr, CompileErrorHandler*)
{
	if(funcptr->is_aliased())
	{
		functionsByName_[funcptr->name].push_back(funcptr);
		functionsBySignature_[funcptr->getSignature()] = funcptr;
		return true;
	}
	return false;
}

void BasicScope::removeFunction(Function* function)
{
	if(!function) return;
	FunctionSignature signature(function->name, function->paramTypes);
	functionsBySignature_.erase(signature); //Erase from signature map
	//Find in name map, and erase
	std::optional<vector<Function*> > foundVector = find<vector<Function*> >(functionsByName_, function->name);
	if(!foundVector) return;
	vector<Function*>& funcvector = *foundVector;
	if(funcvector.size() == 1 && funcvector.back() == function)
	{
		functionsByName_.erase(function->name);
		return;
	}
	for (vector<Function*>::iterator it = funcvector.begin(); it != funcvector.end();)
	{
		Function* f = *it;
		if(f == function) //Erase the function when found
		{
			it = funcvector.erase(it);
			return; //Found function, and erased
		}
	}
}

void BasicScope::setDefaultOption(CompileOptionSetting value)
{
	defaultOption_ = value;
}

void BasicScope::setOption(CompileOption option, CompileOptionSetting value)
{
	assert(option.isValid());
	options_[option] = value;
}

bool BasicScope::can_add(Datum& datum, CompileErrorHandler* errorHandler)
{
	if (std::optional<string> name = datum.getName())
	{
		if (find<Datum*>(namedData_, *name))
		{
			if (errorHandler)
				errorHandler->handleError(
					CompileError::VarRedef(datum.getNode(),
						name->c_str()));
			return false;
		}
	}
	return true;
}

bool BasicScope::add(Datum& datum, CompileErrorHandler* errorHandler)
{
	if (std::optional<string> name = datum.getName())
	{
		if (find<Datum*>(namedData_, *name))
		{
			if (errorHandler)
				errorHandler->handleError(
						CompileError::VarRedef(datum.getNode(),
						                       name->c_str()));
			return false;
		}
		namedData_[*name] = &datum;
	}
	else anonymousData_.push_back(&datum);

	// Script-scope datums are never stack-backed: nonstatic variables live in
	// the script's instance data, statics are globals, and constants are
	// inlined. (The instance var register is assigned after this point, in
	// register_instance_var, so it cannot be checked here.)
	if (!ZScript::isGlobal(datum) && !isScript())
	{
		stackOffsets_[&datum] = stackDepth_++;
		invalidateStackSize();
	}

	return true;
}

bool BasicScope::remove(Datum& datum)
{
	if (datum.type.isObject())
		return false;

	if (!ZScript::isGlobal(datum))
	{
		auto it = stackOffsets_.find(&datum);
		if(it != stackOffsets_.end())
		{
			// Erase it from the manager so it isn't tracked.
			// Don't bother trying to close the hole in the stack - it isn't simple to
			// do, and has caused a few bugs.
			stackOffsets_.erase(it);
			datum.mark_erased();
			return true;
		}
		return false;
	}
	datum.mark_erased();
	return true;
}

// Stack

std::optional<int32_t> BasicScope::getLocalStackOffset(Datum const& datum) const
{
	Datum* key = const_cast<Datum*>(&datum);
	return find<int32_t>(stackOffsets_, key);
}

////////////////////////////////////////////////////////////////
// FileScope

FileScope::FileScope(Scope* parent, string const& filename)
	: BasicScope(parent, NULL, filename), filename_(filename)
{
	//defaultOption_ = CompileOptionSetting::Default; //No, let it default to `Inherit`. -V
}

Scope* FileScope::makeChild(std::string const& name)
{
	Scope* result = BasicScope::makeChild(name);
	if (!result) return NULL;
	if (!getRoot(*this)->registerChild(name, result))
		result = NULL;
	return result;
}

ScriptScope* FileScope::makeScriptChild(Script& script)
{
	ScriptScope* result = BasicScope::makeScriptChild(script);
	if (!result) return NULL;
	if (!getRoot(*this)->registerChild(script.getName(), result))
		result = NULL;
	return result;
}

ClassScope* FileScope::makeClassChild(UserClass& user_class)
{
	ClassScope* result = BasicScope::makeClassChild(user_class);
	if (!result) return NULL;
	if (!getRoot(*this)->registerChild(user_class.getName(), result))
		result = NULL;
	return result;
}

NamespaceScope* FileScope::makeNamespaceChild(ASTNamespace& node)
{
	string name = node.getName();
	if (Scope* scope = find<Scope*>(children_, name).value_or(std::add_pointer<Scope>::type()))
	{
		if(scope->isNamespace())
		{
			NamespaceScope* result = static_cast<NamespaceScope*>(scope);
			return result;
		}
		else return NULL;
	}
	if (Scope* scope = getRoot(*this)->getChild(name))
	{
		if(scope->isNamespace())
		{
			NamespaceScope* result = static_cast<NamespaceScope*>(scope);
			return result;
		}
		else return NULL;
	}
	Namespace* namesp = new Namespace(node);
	NamespaceScope* result = new NamespaceScope(getRoot(*this), getFile(), namesp);
	namesp->setScope(result);
	children_[name] = result;
	getRoot(*this)->registerChild(name, result);
	return result;
}

DataType const* FileScope::addDataType(
		std::string const& name, DataType const* type, AST* node)
{
	DataType const* result = BasicScope::addDataType(name, type, node);
	if (!result) return NULL;
	if (!getRoot(*this)->registerDataType(name, result)) result = NULL;
	return result;
}

bool FileScope::addScriptType(string const& name, ParserScriptType type, AST* node)
{
	if (!BasicScope::addScriptType(name, type, node)) return false;
	if (!getRoot(*this)->registerScriptType(name, type)) return false;
	return true;
}

Function* FileScope::addGetter(
		DataType const* returnType, std::string const& name,
		std::vector<DataType const*> const& paramTypes, vector<shared_ptr<const string>> const& paramNames, int32_t flags, AST* node)
{
	Function* result = BasicScope::addGetter(
			returnType, name, paramTypes, paramNames, flags, node);
	if (!result) return NULL;
	if (!getRoot(*this)->registerGetter(name, result))
		result = NULL;
	return result;
}

Function* FileScope::addSetter(
		DataType const* returnType, std::string const& name,
		std::vector<DataType const*> const& paramTypes, vector<shared_ptr<const string>> const& paramNames, int32_t flags, AST* node)
{
	Function* result = BasicScope::addSetter(
			returnType, name, paramTypes, paramNames, flags, node);
	if (!result) return NULL;
	if (!getRoot(*this)->registerSetter(name, result))
		result = NULL;
	return result;
}

Function* FileScope::addFunction(
		DataType const* returnType, std::string const& name,
		std::vector<DataType const*> const& paramTypes, vector<shared_ptr<const string>> const& paramNames, int32_t flags, ASTFuncDecl* node, CompileErrorHandler* handler, Scope* subscope)
{
	Function* result = BasicScope::addFunction(
			returnType, name, paramTypes, paramNames, flags, node, handler, subscope);
	if (!result) return NULL;
	if (!getRoot(*this)->registerFunction(result))
		result = NULL;
	return result;
}
bool FileScope::addAlias(Function* funcptr, CompileErrorHandler* handler)
{
	if(!BasicScope::addAlias(funcptr, handler))
		return false;
	if(!getRoot(*this)->registerFunction(funcptr))
		return false;
	return true;
}
void FileScope::removeFunction(Function* function)
{
	BasicScope::removeFunction(function);
	getRoot(*this)->removeFunction(function);
}
void FileScope::removeLocalFunction(Function* function)
{
	BasicScope::removeFunction(function);
}

bool FileScope::can_add(Datum& datum, CompileErrorHandler* errorHandler)
{
	if (!BasicScope::can_add(datum, errorHandler))
		return false;
	// Check in root scope if it's named.
	if (std::optional<string> name = datum.getName())
		if (getRoot(*this)->getLocalDatum(*name))
		{
			if (errorHandler)
				errorHandler->handleError(
					CompileError::VarRedef(datum.getNode(),
						name->c_str()));
			return false;
		}
	return true;
}
bool FileScope::add(Datum& datum, CompileErrorHandler* errorHandler)
{
	if (!can_add(datum, errorHandler))
		return false;

	BasicScope::add(datum, errorHandler);
	// Register in root scope if it's named.
	if (std::optional<string> name = datum.getName())
		getRoot(*this)->registerDatum(*name, &datum);

	return true;
}

////////////////////////////////////////////////////////////////
// RootScope

namespace // file local
{
	int32_t calculateStackSize(Scope* scope)
	{
		int32_t greatestSize = scope->getLocalStackDepth();
		vector<Scope*> children = scope->getChildren();
		for (vector<Scope*>::const_iterator it = children.begin();
		     it != children.end(); ++it)
		{
			int32_t size = calculateStackSize(*it);
			if (greatestSize < size) greatestSize = size;
		}
		return greatestSize;
	}
};

RootScope::RootScope(TypeStore& typeStore)
	: BasicScope(typeStore, "root")
{}

std::optional<int32_t> RootScope::getRootStackSize() const
{
	if (!stackSize_)
	{
		RootScope* mutableThis = const_cast<RootScope*>(this);
		stackSize_ = calculateStackSize(mutableThis);
	}
	return stackSize_;
}

// Single

Scope* RootScope::getChild(std::string const& name) const
{
	Scope* result = BasicScope::getChild(name);
	if (!result)
		result = find<Scope*>(descChildren_, name).value_or(std::add_pointer<Scope>::type());
	return result;
}

DataType const* RootScope::getLocalDataType(string const& name) const
{
	DataType const* result = BasicScope::getLocalDataType(name);
	if (!result)
		result = find<DataType const*>(descDataTypes_, name).value_or(std::add_pointer<DataType const>::type());
	return result;
}

std::optional<ParserScriptType> RootScope::getLocalScriptType(string const& name) const
{
	if (std::optional<ParserScriptType> result = BasicScope::getLocalScriptType(name))
		return result;
	return find<ParserScriptType>(descScriptTypes_, name);
}

ZClass* RootScope::getLocalClass(string const& name) const
{
	ZClass* result = BasicScope::getLocalClass(name);
	if (!result)
		result = find<ZClass*>(descClasses_, name).value_or(std::add_pointer<ZClass>::type());
	return result;
}

Datum* RootScope::getLocalDatum(string const& name) const
{
	Datum* result = BasicScope::getLocalDatum(name);
	if (!result)
		result = find<Datum*>(descData_, name).value_or(std::add_pointer<Datum>::type());
	return result;
}

Function* RootScope::getLocalGetter(string const& name) const
{
	Function* result = BasicScope::getLocalGetter(name);
	if (!result)
		result = find<Function*>(descGetters_, name).value_or(std::add_pointer<Function>::type());
	return result;
}

Function* RootScope::getLocalSetter(string const& name) const
{
	Function* result = BasicScope::getLocalSetter(name);
	if (!result)
		result = find<Function*>(descSetters_, name).value_or(std::add_pointer<Function>::type());
	return result;
}

Function* RootScope::getLocalFunction(
		FunctionSignature const& signature) const
{
	Function* result = BasicScope::getLocalFunction(signature);
	if (!result)
		result = find<Function*>(descFunctionsBySignature_, signature)
			.value_or(std::add_pointer<Function>::type());
	return result;
}

vector<Function*> RootScope::getLocalFunctions(string const& name) const
{
	vector<Function*> results(BasicScope::getLocalFunctions(name));
	if (std::optional<vector<Function*> > desc =
	    	find<vector<Function*> >(descFunctionsByName_, name))
		appendElements(results, *desc);
	return results;
}

// All

vector<Datum*> RootScope::getLocalData() const
{
	vector<Datum*> results(BasicScope::getLocalData());
	appendElements(results, getSeconds<Datum*>(descData_));
	return results;
}

vector<Function*> RootScope::getLocalFunctions() const
{
	vector<Function*> results(BasicScope::getLocalFunctions());
	appendElements(results, getSeconds<Function*>(descFunctionsBySignature_));
	return results;
}

vector<Function*> RootScope::getLocalGetters() const
{
	vector<Function*> results(BasicScope::getLocalGetters());
	appendElements(results, getSeconds<Function*>(descGetters_));
	return results;
}

vector<Function*> RootScope::getLocalSetters() const
{
	vector<Function*> results(BasicScope::getLocalSetters());
	appendElements(results, getSeconds<Function*>(descSetters_));
	return results;
}

// Register

bool RootScope::registerChild(string const& name, Scope* child)
{
	if (getChild(name)) return false;
	descChildren_[name] = child;
	return true;
}



bool RootScope::registerDataType(string const& name, DataType const* type)
{
	if (getLocalDataType(name)) return false;
	descDataTypes_[name] = type;
	return true;
}

bool RootScope::registerScriptType(std::string const& name, ParserScriptType type)
{
	if (getLocalScriptType(name)) return false;
	descScriptTypes_[name] = type;
	return true;
}

bool RootScope::registerClass(string const& name, ZClass* klass)
{
	if (getLocalClass(name)) return false;
	descClasses_[name] = klass;
	return true;
}

bool RootScope::registerDatum(string const& name, Datum* datum)
{
	if (getLocalDatum(name)) return false;
	descData_[name] = datum;
	return true;
}

bool RootScope::registerGetter(string const& name, Function* getter)
{
	if (getLocalGetter(name)) return false;
	descGetters_[name] = getter;
	return true;
}

bool RootScope::registerSetter(string const& name, Function* setter)
{
	if (getLocalSetter(name)) return false;
	descSetters_[name] = setter;
	return true;
}

bool RootScope::registerFunction(Function* function)
{
	FunctionSignature signature(*function);
	if (getLocalFunction(signature)) return false;
	descFunctionsByName_[signature.name].push_back(function);
	descFunctionsBySignature_[signature] = function;
	return true;
}

void RootScope::removeFunction(Function* function)
{
	if(!function) return;
	BasicScope::removeFunction(function); //Remove from basic scope maps
	//Make sure it is removed from its parent file!
	function->getInternalScope()->getFile()->removeLocalFunction(function);

	FunctionSignature signature(function->name, function->paramTypes);
	descFunctionsBySignature_.erase(signature); //Erase from signature map
	//Find in name map, and erase
	std::optional<vector<Function*> > foundVector = find<vector<Function*> >(descFunctionsByName_, function->name);
	if(!foundVector) return;
	vector<Function*>& funcvector = *foundVector;
	if(funcvector.size() == 1 && funcvector.back() == function)
	{
		descFunctionsByName_.erase(function->name);
		return;
	}
	for (vector<Function*>::iterator it = funcvector.begin(); it != funcvector.end();)
	{
		Function* f = *it;
		if(f == function) //Erase the function when found
		{
			it = funcvector.erase(it);
			return; //Found function, and erased
		}
	}
}

std::optional<Function*> RootScope::getDescFuncBySig(FunctionSignature& sig)
{
	return find<Function*>(descFunctionsBySignature_, sig);
}

// Guard against duplicate imports.
bool RootScope::checkImport(ASTImportDecl* node, CompileErrorHandler*)
{
	if(node->wasChecked()) return true;
	node->check();
	string fname = node->getFilename();
	if (find<ASTImportDecl*>(importsByName_, fname).value_or(std::add_pointer<ASTImportDecl>::type()))
	{
		node->disable();
		return false;
	}

	importsByName_[fname] = node;
	return true; //Allow import
}

bool RootScope::isImported(string const& path)
{
	if(find<ASTImportDecl*>(importsByName_, path).value_or(std::add_pointer<ASTImportDecl>::type()))
		return true;
	return false;
}

////////////////////////////////////////////////////////////////
// ScriptScope

ScriptScope::ScriptScope(Scope* parent, FileScope* parentFile, Script& script)
	: BasicScope(parent, parentFile, script.getName()), script(script)
{}

////////////////////////////////////////////////////////////////
// ClassScope

ClassScope::ClassScope(Scope* parent, FileScope* parentFile, UserClass& user_class)
	: BasicScope(parent, parentFile, user_class.getName()), user_class(user_class), destructor_(nullptr)
{}

bool ClassScope::add(Datum& datum, CompileErrorHandler* errorHandler)
{
	if(UserClassVar* ucv = dynamic_cast<UserClassVar*>(&datum))
	{
		if (std::optional<string> name = ucv->getName())
		{
			if (find<UserClassVar*>(classData_, *name))
			{
				if (errorHandler)
					errorHandler->handleError(
							CompileError::VarRedef(ucv->getNode(),
												   name->c_str()));
				return false;
			}
			classData_[*name] = ucv;

			bool internal = ucv->getNode()->list->internal;
			if (internal)
			{
				// scope.addFunction(returnType, varName, paramTypes, blankParams, entry.funcFlags);
				// addGetter(&ucv->type, name.value(), {}, {}, FUNCFLAG_READ_ONLY);
				// if (ucv)
				// addSetter(&ucv->type, name.value(), {}, {}, FUNCFLAG_READ_ONLY);
				return true;
			}

			ucv->setOrder(classData_.size());
			if (!ZScript::isGlobal(datum))
			{
				stackOffsets_[&datum] = stackDepth_++;
				invalidateStackSize();
			}
			return true;
		}
		return false;
	}
	else return BasicScope::add(datum, errorHandler);
}

void ClassScope::removeFunction(Function* function)
{
	BasicScope::removeFunction(function);

	FunctionSignature signature(function->name, function->paramTypes);
	constructorsBySignature_.erase(signature);
}

void ClassScope::parse_ucv()
{
	std::vector<UserClassVar*> ucvs = getSeconds<UserClassVar*>(classData_);
	
	//Sort them in proper order, or access will be wrong
	std::map<int32_t,UserClassVar*> ucv_map;
	for(auto ucv : ucvs)
		ucv_map[ucv->getOrder()] = ucv;
	ucvs = getSeconds<UserClassVar*>(ucv_map);
	
	int32_t ind = 0;
	for(auto ucv : ucvs) //Variables first
	{
		if(ucv->type.isArray()) continue;
		ucv->setIndex(ind++);
	}
	for(auto ucv : ucvs) //Then arrays
	{
		if(!ucv->type.isArray()) continue;
		ucv->setIndex(ind++);
	}
}

UserClassVar* ClassScope::getClassVar(std::string const& name) const
{
	if (auto var = find<UserClassVar*>(classData_, name))
	{
		return *var;
	}

	if (user_class.getBaseClass())
	{
		if (auto var = user_class.getBaseClass()->getScope().getClassVar(name))
		{
			return var;
		}
	}
	return nullptr;
}

const std::map<std::string, UserClassVar*>& ClassScope::getClassData()
{
	return classData_;
}

std::vector<Function*> ClassScope::getLocalFunctions(std::string const& name) const
{
	auto functions = BasicScope::getLocalFunctions(name);
	if (user_class.getBaseClass())
		appendElements(functions, user_class.getBaseClass()->getScope().getLocalFunctions(name));
	return functions;
}

Function* ClassScope::getLocalGetter(std::string const& name) const
{
	auto function = BasicScope::getLocalGetter(name);
	if (function)
		return function;

	if (user_class.getBaseClass())
		return user_class.getBaseClass()->getScope().getLocalGetter(name);

	return nullptr;
}

Function* ClassScope::getLocalSetter(std::string const& name) const
{
	auto function = BasicScope::getLocalSetter(name);
	if (function)
		return function;

	if (user_class.getBaseClass())
		return user_class.getBaseClass()->getScope().getLocalSetter(name);

	return nullptr;
}

std::vector<Function*> ClassScope::getConstructors() const
{
	return getSeconds<Function*>(constructorsBySignature_);
}
std::vector<Function*> ClassScope::getDestructor() const
{
	std::vector<Function*> v;
	if(destructor_) v.push_back(destructor_);
	return v;
}

Function* ClassScope::addFunction(
		DataType const* returnType, string const& name,
		vector<DataType const*> const& paramTypes, vector<shared_ptr<const string>> const& paramNames, int32_t flags, ASTFuncDecl* node, CompileErrorHandler* handler, Scope* subscope)
{
	bool constructor = (flags&FUNCFLAG_CONSTRUCTOR);
	bool destructor = (flags&FUNCFLAG_DESTRUCTOR);
	bool condes = constructor||destructor;
	bool prototype = false;
	optional<int32_t> defRet;
	if(condes && name.compare(user_class.getName()))
	{
		if(constructor)
			handler->handleError(CompileError::NameMismatchC(node, name.c_str(), user_class.getName().c_str()));
		else handler->handleError(CompileError::NameMismatchD(node, name.c_str(), user_class.getName().c_str()));
		return NULL;
	}
	if(destructor && paramTypes.size())
	{
		handler->handleError(CompileError::DestructorParam(node, name.c_str()));
		return NULL;
	}
	if(node)
	{
		prototype = node->prototype;
		if(prototype)
		{
			if(auto expr = node->defaultReturn.get())
				defRet = expr->getCompileTimeValue(handler, this);
		}
	}
	FunctionSignature signature(name, paramTypes);
	Function* foundFunc = NULL;
	std::optional<Function*> optFunc;
	if(constructor)
		optFunc = find<Function*>(constructorsBySignature_, signature);
	else if(destructor)
		optFunc = destructor_ ? std::optional<Function*>(destructor_) : std::optional<Function*>(std::nullopt);
	else
		optFunc = find<Function*>(functionsBySignature_, signature);
	
	if(optFunc)
		foundFunc = *optFunc;
	if (foundFunc)
	{
		if(foundFunc->prototype) //Prototype function declared
		{
			if(prototype) //Another identical prototype being declared
			{
				//Check default returns
				std::optional<int32_t> val = foundFunc->defaultReturn;
				if(!defRet || !val || (*defRet != *val)) //Different or erroring default returns
				{
					handler->handleError(CompileError::BadDefaultReturn(node, node->getName()));
					return NULL;
				}
				else //Same default return; disable duplicate prototype without error
				{
					node->disable();
					return NULL; //NULL return gives no error if 'node->prototype'
				}
			}
			else //Function can be replaced by the new implementation of the prototype definition
			{
				//Remove the unneeded prototype function
				removeFunction(foundFunc);
				//Disable the node which defined the prototype function, and nullify its pointer to the Function
				foundFunc->node->func = NULL;
				foundFunc->node->disable();
				//Delete the Function* to free memory
				delete foundFunc;
				//Continue to construct the new function
			}
		}
		else return NULL; //NULL return gives no error if 'node->prototype'
	}

	Function* fun = new Function(
			returnType, name, paramTypes, paramNames, ScriptParser::getUniqueFuncID(), flags, 0, prototype, defRet);
	fun->node = node;
	if(!subscope)
		subscope = this;
	fun->setExternalScope(subscope);
	fun->setInternalScope(subscope->makeFunctionChild(*fun));
	if(node)
	{
		fun->numOptionalParams = node->optparams.size();
	}
	if (flags&FUNCFLAG_INTERNAL)
	{
		if (fun->getFlag(FUNCFLAG_NIL))
		{
			delete fun;
			return nullptr;
		}
	}
	
	if(constructor)
		constructorsBySignature_[signature] = fun;
	else if(destructor)
		destructor_ = fun;
	else
	{
		functionsByName_[name].push_back(fun);
		functionsBySignature_[signature] = fun;
	}
	return fun;
}

////////////////////////////////////////////////////////////////
// FunctionScope

FunctionScope::FunctionScope(Scope* parent, FileScope* parentFile, Function& function)
	: BasicScope(parent, parentFile, function.name), function(function)
{
	// Functions have their own stack.
	stackDepth_ = 0;
}

std::optional<int32_t> FunctionScope::getRootStackSize() const
{
	if (!stackSize)
	{
		FunctionScope* mutableThis = const_cast<FunctionScope*>(this);
		stackSize = calculateStackSize(mutableThis);
	}
	return stackSize;
}

////////////////////////////////////////////////////////////////
// NamespaceScope

NamespaceScope::NamespaceScope(Scope* parent, FileScope* parentFile, Namespace* namesp)
	: BasicScope(parent, parentFile, namesp->getName()), namesp(namesp), current_lexical_scope(nullptr)
{}

NamespaceScope::~NamespaceScope()
{
	delete namesp;
}

////////////////////////////////////////////////////////////////
// InlineScope

InlineScope::InlineScope(Scope* parent, FileScope* parentFile, ASTExprCall* node, ASTBlock* block)
	: BasicScope(parent, parentFile), node(node), block(block)
{}

////////////////////////////////////////////////////////////////
// ZClass

ZClass::ZClass(TypeStore& typeStore, string const& name, int32_t id)
	: BasicScope(typeStore), name(name), id(id)
{}
